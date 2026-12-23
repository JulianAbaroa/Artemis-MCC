"""
ppo.py
PPO in one file, in the style of CleanRL (DA0147): an MLP actor-critic with one categorical head per MultiDiscrete branch, GAE,
clipped objective. Agents of an environment step together and their transitions are pooled (shared parameters). The logic ticks
are paused while the network trains (Bridge.paused, DA0143), so the game never waits on an update.
With PpoConfig.memory the network has a GRU: each agent carries its own state along a round and the update trains on whole sequences of
decisions. Without it (the default) the network and the update are the ones from before the memory existed.
"""
import json
import os
import time
from dataclasses import dataclass

import numpy as np
import torch
from torch import nn

from ..semantic import Event

# What the advantages are normalized over: each minibatch, or once the whole batch of the update.
ADV_NORMS = ("minibatch", "batch")


@dataclass
class PpoConfig:
    steps: int = 2048
    gamma: float = 0.99
    gae_lambda: float = 0.95
    learning_rate: float = 3e-4
    epochs: int = 4
    minibatch: int = 512
    clip: float = 0.2
    value_coef: float = 0.5
    entropy_coef: float = 0.01
    max_grad_norm: float = 0.5
    hidden: int = 256
    # Size of the GRU, 0 = without memory. sequence: most decisions of one agent the gradient goes back through (128 = 10.7 s of game at period 5).
    memory: int = 0
    sequence: int = 128
    adv_norm: str = "minibatch"


def Layer(inputs, outputs, std=np.sqrt(2)):
    layer = nn.Linear(inputs, outputs)
    nn.init.orthogonal_(layer.weight, std)
    nn.init.constant_(layer.bias, 0.0)
    return layer


def MemoryOf(state):
    """Size of the memory of a saved policy (its state_dict), 0 without one: the file says it by itself."""
    weight = state.get("memory.weight_hh_l0")
    return 0 if weight is None else int(weight.shape[1])


class Policy(nn.Module):
    """body -> (GRU, added to the body) -> actor and critic. features() goes through the body and the memory; choose(), critic and best() answer from
    the features. act() does both in one call, for a policy without memory."""

    def __init__(self, obs_size, nvec, hidden, memory=0):
        super().__init__()
        self.nvec = list(nvec)
        self.body = nn.Sequential(Layer(obs_size, hidden), nn.Tanh(), Layer(hidden, hidden), nn.Tanh())
        self.actor = Layer(hidden, sum(self.nvec), std=0.01)
        self.critic = Layer(hidden, 1, std=1.0)
        self.memory_size = int(memory)
        if self.memory_size:
            self.memory = nn.GRU(hidden, self.memory_size, batch_first=True)
            self.recall = nn.Linear(self.memory_size, hidden)
            self._silence_memory()

    def _silence_memory(self):
        """The projection of the memory at zero: the policy answers exactly like the same one without memory, whatever the state says."""
        nn.init.zeros_(self.recall.weight)
        nn.init.zeros_(self.recall.bias)

    def initial_state(self, count):
        """The memory of count agents at the start of a round [count, memory], None without memory."""
        return torch.zeros(count, self.memory_size) if self.memory_size else None

    def features(self, obs, state=None):
        """obs: [N, obs_size], one decision of N agents, or [S, L, obs_size], S sequences of L decisions. state: [N or S, memory], the memory before
        the first decision (initial_state at the start of a round). Returns the features, shaped as obs, and the memory after the last one
        (None without memory). The state given is not modified."""
        hidden = self.body(obs)
        if not self.memory_size:
            return hidden, None
        if state is None:
            raise ValueError("a policy with memory needs the state of each agent (initial_state at the start of a round)")
        is_one = obs.dim() == 2
        recalled, last = self.memory(hidden[:, None] if is_one else hidden, state[None])
        return hidden + self.recall(recalled[:, 0] if is_one else recalled), last[0]

    def choose(self, features, actions=None):
        """Samples (or scores) the branches. Returns actions, their log probability, the entropy and the value."""
        logits = torch.split(self.actor(features), self.nvec, dim=-1)
        dists = [torch.distributions.Categorical(logits=l) for l in logits]
        if actions is None:
            actions = torch.stack([d.sample() for d in dists], dim=-1)
        log_prob = torch.stack([d.log_prob(a) for d, a in zip(dists, actions.unbind(-1))], dim=-1).sum(-1)
        entropy = torch.stack([d.entropy() for d in dists], dim=-1).sum(-1)
        return actions, log_prob, entropy, self.critic(features).squeeze(-1)

    def best(self, features):
        """The most likely action of each branch (argmax of its logits), for playing a trained policy without sampling (PL.1)."""
        logits = torch.split(self.actor(features), self.nvec, dim=-1)
        return torch.stack([l.argmax(dim=-1) for l in logits], dim=-1)

    def act(self, obs, actions=None):
        return self.choose(self.features(obs)[0], actions)

    def load_compatible(self, state):
        """Loads the weights of an earlier policy (DA0388). A bigger observation than the checkpoint's (the new columns are added at the END
        of the obs) copies the old columns of the first layer and leaves the new ones at 0, so the network answers the old obs the same
        whatever the new entries say. Everything else must match in shape: another hidden size, action space (branches) or a smaller
        observation raise ValueError. A checkpoint without memory starts a policy with memory: the memory is new and silent, so it answers the
        same; the other way round, or another size of memory, raises ValueError. return: (obs size of the checkpoint, obs size now)."""
        own = self.state_dict()
        saved = MemoryOf(state)
        if saved != self.memory_size and saved:
            raise ValueError(f"the checkpoint has a memory of {saved}, the policy {self.memory_size or 'none'}: use --memory {saved}")
        if saved != self.memory_size:
            self._silence_memory()
            state = {**state, **{name: tensor for name, tensor in own.items() if name.startswith(("memory.", "recall."))}}
        if set(state) != set(own):
            raise ValueError(f"the checkpoint has other parameters than the policy: {sorted(set(state) ^ set(own))}")
        first = "body.0.weight"
        for name, tensor in state.items():
            if name == first:
                continue
            if tensor.shape != own[name].shape:
                hint = " (another action space: the branches must be the same)" if name.startswith("actor") else ""
                raise ValueError(f"{name}: the checkpoint has shape {tuple(tensor.shape)}, the policy {tuple(own[name].shape)}{hint}")
        old, new = state[first], own[first]
        if old.shape[0] != new.shape[0]:
            raise ValueError(f"{first}: the checkpoint has {old.shape[0]} hidden units, the policy {new.shape[0]}")
        if old.shape[1] > new.shape[1]:
            raise ValueError(f"the observation is smaller than the checkpoint's ({new.shape[1]} < {old.shape[1]}): only new columns at the end are supported")
        with torch.no_grad():
            for name, tensor in state.items():
                if name != first:
                    own[name].copy_(tensor)
            new.zero_()
            new[:, :old.shape[1]] = old
        self.load_state_dict(own)
        return old.shape[1], new.shape[1]


def Normalize(values):
    """Mean 0 and deviation 1. A single value has no deviation: 0."""
    if len(values) < 2:
        return torch.zeros_like(values)
    return (values - values.mean()) / (values.std() + 1e-8)


class Ppo:
    """Collects config.steps decisions per agent from the environment, then trains on them with the ticks paused."""

    def __init__(self, env, bridge, obs_size, nvec, config: PpoConfig = None, log=print):
        self.env = env
        self.bridge = bridge
        self.config = config or PpoConfig()
        if self.config.adv_norm not in ADV_NORMS:
            raise ValueError(f"unknown adv_norm {self.config.adv_norm!r} (have: {', '.join(ADV_NORMS)})")
        if self.config.memory < 0 or self.config.sequence < 1:
            raise ValueError(f"memory {self.config.memory} and sequence {self.config.sequence}: at least 0 and 1")
        self.policy = Policy(obs_size, nvec, self.config.hidden, self.config.memory)
        self.optimizer = torch.optim.Adam(self.policy.parameters(), lr=self.config.learning_rate, eps=1e-5)
        self.log = log
        self.observations = None
        # {agent: its memory before the decision of self.observations}, empty without memory. Every round starts it again.
        self.states = {}
        self.episode_returns = {}
        self.finished = []
        self.counts = {}
        self.global_step = 0
        self.update_index = 0
        self.episode_events = {}
        self.episode_started = time.time()
        # (match_id, GameTick) of the first tick of the episode (DA0430), None when the environment has no clock.
        self.episode_start = None
        self.metrics = None
        self.completed = 0
        # {map: decisions played on it} in the last collect(), empty when the environment names no map.
        self.maps = {}
        # The "episode" rows written so far (update, seconds, terminated...), what a stop rule reads (plateau.py).
        self.episode_rows = []

    def _start_episode(self):
        self.observations, _ = self.env.reset()
        if self.config.memory:
            self.states = {h: self.policy.initial_state(1)[0] for h in self.observations}
        self.episode_returns = {h: 0.0 for h in self.observations}
        self.episode_events = {h: {} for h in self.observations}
        self.episode_started = time.time()
        self.episode_start = getattr(self.env, "clock", None)

    def _write_metrics(self, row):
        if row["kind"] == "episode":
            self.episode_rows.append(row)
        if self.metrics:
            self.metrics.write(json.dumps(row) + "\n")
            self.metrics.flush()

    def collect(self):
        """Plays config.steps decisions. Returns the batch of every agent, flattened. With memory it also has "memory" (the state each row was played
        from) and "sequences" (the rows of each sequence, _sequences)."""
        c = self.config
        if self.observations is None:
            self._start_episode()
        rows = {"obs": [], "actions": [], "log_prob": [], "values": [], "rewards": [], "dones": [], "agent": []}
        if c.memory:
            rows["memory"] = []
        per_agent = {}
        self.maps = {}
        for _ in range(c.steps):
            handles = list(self.observations)
            obs = torch.as_tensor(np.stack([self.observations[h] for h in handles]))
            before = torch.stack([self.states[h] for h in handles]) if c.memory else None
            with torch.no_grad():
                features, after = self.policy.features(obs, before)
                actions, log_prob, _, values = self.policy.choose(features)
            if c.memory:
                self.states = {h: after[i] for i, h in enumerate(handles)}
            name = getattr(self.env, "map_name", None)
            if name is not None:
                self.maps[name] = self.maps.get(name, 0) + 1
            next_obs, rewards, terminated, truncated, infos = self.env.step(
                {h: actions[i].numpy() for i, h in enumerate(handles)})
            for i, h in enumerate(handles):
                reward = rewards[h]
                if truncated[h] and not terminated[h]:
                    # Time cut: bootstrap with the value of the state the episode was cut in.
                    # At a cut by another match that state is the one just played (CtfEnv._cut_by_new_match): the memory has already seen it.
                    is_played = c.memory and infos[h].get("new_match")
                    reward += c.gamma * (float(values[i]) if is_played else self._value_after(h, next_obs[h]))
                per_agent.setdefault(h, []).append(len(rows["obs"]))
                rows["obs"].append(obs[i].numpy())
                rows["actions"].append(actions[i].numpy())
                rows["log_prob"].append(float(log_prob[i]))
                rows["values"].append(float(values[i]))
                rows["rewards"].append(reward)
                rows["dones"].append(float(terminated[h] or truncated[h]))
                rows["agent"].append(h)
                if c.memory:
                    rows["memory"].append(before[i].numpy())
                self.episode_returns[h] += rewards[h]
                for name in infos[h]["events"]:
                    self.counts[name] = self.counts.get(name, 0) + 1
                    events = self.episode_events.setdefault(h, {})
                    events[name] = events.get(name, 0) + 1
            self.global_step += 1
            if any(terminated.values()) or any(truncated.values()):
                self.finished += list(self.episode_returns.values())
                # DA0430: where the episode lies in the match, for the index of the theater. A cut by another match (DA0372) keeps the
                # match_id of its start and the tick of its last tick: the clock of the env stays in the old match.
                start, end = self.episode_start, getattr(self.env, "clock", None)
                self._write_metrics({"kind": "episode", "time": time.time(), "update": self.update_index,
                                     "pid": getattr(self.bridge, "pid", None),
                                     "match_id": start[0] if start else None,
                                     "tick_start": start[1] if start else None,
                                     "tick_end": end[1] if end else None,
                                     "step": self.global_step, "episode": len(self.finished),
                                     "seconds": round(time.time() - self.episode_started, 2),
                                     "terminated": any(terminated.values()),
                                     "map": getattr(self.env, "map_name", None),
                                     "cut": getattr(self.env, "cut_reason", None),
                                     "agents": {str(h): {"return": round(r, 4), "events": self.episode_events.get(h, {}),
                                                         "took": Event.FlagTaken.name in self.episode_events.get(h, {}),
                                                         "captured": Event.FlagCaptured.name in self.episode_events.get(h, {})}
                                                for h, r in self.episode_returns.items()}})
                self._start_episode()
            else:
                self.observations = next_obs
        # Value of the state each agent is left in, for the bootstrap of the last step.
        last_values = {h: self._value_after(h, o) for h, o in self.observations.items()}
        batch = {k: np.asarray(v) for k, v in rows.items() if k != "agent"}
        batch["advantages"] = np.zeros(len(rows["obs"]), dtype=np.float32)
        for h, indices in per_agent.items():
            gae = 0.0
            next_value = last_values.get(h, 0.0)
            for i in reversed(indices):
                non_terminal = 1.0 - batch["dones"][i]
                delta = batch["rewards"][i] + c.gamma * next_value * non_terminal - batch["values"][i]
                gae = delta + c.gamma * c.gae_lambda * non_terminal * gae
                batch["advantages"][i] = gae
                next_value = batch["values"][i]
        batch["returns"] = batch["advantages"] + batch["values"]
        if c.memory:
            batch["sequences"] = self._sequences(per_agent, batch["dones"])
        return batch

    def _value_after(self, handle, obs):
        """Value of the state the agent is left in, with the memory it has now. The memory does not move: when the round goes on, the next
        collect() plays that same observation."""
        state = self.states[handle][None] if self.config.memory else None
        with torch.no_grad():
            features, _ = self.policy.features(torch.as_tensor(obs)[None], state)
            return float(self.policy.critic(features)[0, 0])

    def _sequences(self, per_agent, dones):
        """The rows of each agent in order, cut every config.sequence decisions and at the end of each round: no sequence mixes two agents or
        two rounds, so the memory never starts again inside one."""
        sequences = []
        for indices in per_agent.values():
            current = []
            for i in indices:
                current.append(i)
                if dones[i] or len(current) == self.config.sequence:
                    sequences.append(torch.as_tensor(current))
                    current = []
            if current:
                sequences.append(torch.as_tensor(current))
        return sequences

    def _minibatches(self, size, sequences):
        """One epoch: yields (rows, sequences of those rows). Without memory the rows are loose steps in random order and there are no sequences.
        With it, whole sequences in random order: as many as make config.minibatch steps when they are full, and the ones left over are shared
        out. Rounds shorter than a sequence give more minibatches with fewer steps."""
        c = self.config
        if not c.memory:
            order = torch.randperm(size)
            for start in range(0, size, c.minibatch):
                yield order[start:start + c.minibatch], None
            return
        order = torch.randperm(len(sequences))
        for part in torch.tensor_split(order, max(1, len(sequences) // max(1, c.minibatch // c.sequence))):
            chosen = [sequences[i] for i in part.tolist()]
            yield torch.cat(chosen), chosen

    def _score(self, obs, actions, memory, index, sequences):
        """log probability, entropy and value of the rows of index with the policy of now. With memory every sequence is played again from the
        state its first row was played from; the padding of the short ones is left out before the heads, so nothing of it is trained on."""
        if sequences is None:
            return self.policy.act(obs[index], actions[index])[1:]
        lengths = torch.as_tensor([len(s) for s in sequences])
        padded = nn.utils.rnn.pad_sequence([obs[s] for s in sequences], batch_first=True)
        features, _ = self.policy.features(padded, memory[torch.stack([s[0] for s in sequences])])
        is_real = torch.arange(padded.shape[1])[None] < lengths[:, None]
        return self.policy.choose(features[is_real], actions[index])[1:]

    def update(self, batch):
        c = self.config
        obs = torch.as_tensor(batch["obs"], dtype=torch.float32)
        actions = torch.as_tensor(batch["actions"], dtype=torch.int64)
        old_log_prob = torch.as_tensor(batch["log_prob"], dtype=torch.float32)
        advantages = torch.as_tensor(batch["advantages"], dtype=torch.float32)
        returns = torch.as_tensor(batch["returns"], dtype=torch.float32)
        memory = torch.as_tensor(batch["memory"], dtype=torch.float32) if c.memory else None
        if c.adv_norm == "batch":
            advantages = Normalize(advantages)
        stats = []
        for _ in range(c.epochs):
            for index, sequences in self._minibatches(len(obs), batch.get("sequences")):
                log_prob, entropy, values = self._score(obs, actions, memory, index, sequences)
                ratio = (log_prob - old_log_prob[index]).exp()
                adv = advantages[index]
                if c.adv_norm == "minibatch":
                    adv = Normalize(adv)
                policy_loss = torch.max(-adv * ratio, -adv * ratio.clamp(1 - c.clip, 1 + c.clip)).mean()
                value_loss = 0.5 * (values - returns[index]).pow(2).mean()
                loss = policy_loss + c.value_coef * value_loss - c.entropy_coef * entropy.mean()
                self.optimizer.zero_grad()
                loss.backward()
                nn.utils.clip_grad_norm_(self.policy.parameters(), c.max_grad_norm)
                self.optimizer.step()
                with torch.no_grad():
                    stats.append((float(policy_loss), float(value_loss), float(entropy.mean()),
                                  float(((ratio - 1) - (ratio.log())).mean())))
        return np.mean(stats, axis=0)

    def train(self, updates, checkpoint=None, snapshots=None, snapshot_every=50, metrics=None, stop=None, graceful=()):
        """checkpoint: path of the last policy, written after every update. snapshots: folder where policy_uNNNNN.pt is kept
        before the first update and every snapshot_every updates (the policies replayed later at x1). metrics: path of a JSON
        lines file with one row per update and one per finished episode.
        stop: function (update) -> reason or None, asked after every update (DA0391); a reason ends the training. graceful: exception
        types (the scenario ended, RT.1) that end it the same way. Either way the last policy and a snapshot are saved, a "stop" row goes
        to the metrics and the log, and the reason is returned; None when all the updates ran."""
        if snapshots:
            os.makedirs(snapshots, exist_ok=True)
            torch.save(self.policy.state_dict(), os.path.join(snapshots, "policy_u00000.pt"))
        self.metrics = open(metrics, "a", encoding="ascii") if metrics else None
        self.completed = 0
        reason = None
        try:
            reason = self._train(updates, checkpoint, snapshots, snapshot_every, stop)
        except graceful as error:
            reason = f"{type(error).__name__}: {error}"
        try:
            if reason:
                self._finish(reason, checkpoint, snapshots)
            return reason
        finally:
            if self.metrics:
                self.metrics.close()
                self.metrics = None

    def _finish(self, reason, checkpoint, snapshots):
        """Early end: the policy of the last finished update is the last policy and gets its snapshot."""
        if checkpoint:
            torch.save(self.policy.state_dict(), checkpoint)
        if snapshots:
            torch.save(self.policy.state_dict(), os.path.join(snapshots, f"policy_u{self.completed:05d}.pt"))
        self._write_metrics({"kind": "stop", "time": time.time(), "update": self.completed, "step": self.global_step, "reason": reason})
        self.log(f"stop at update {self.completed}: {reason}")

    def _train(self, updates, checkpoint, snapshots, snapshot_every, stop=None):
        for update in range(1, updates + 1):
            self.update_index = update
            started = time.time()
            batch = self.collect()
            collected = time.time()
            with self.bridge.paused():
                policy_loss, value_loss, entropy, kl = self.update(batch)
                if checkpoint:
                    torch.save(self.policy.state_dict(), checkpoint)
                if snapshots and update % snapshot_every == 0:
                    torch.save(self.policy.state_dict(), os.path.join(snapshots, f"policy_u{update:05d}.pt"))
            # The rounds that were running during the update did not play while the ticks were paused.
            self.episode_started += time.time() - collected
            self.completed = update
            recent = self.finished[-20:]
            self._write_metrics({"kind": "update", "time": time.time(), "update": update, "step": self.global_step,
                                 "episodes": len(self.finished), "return20": float(np.mean(recent)) if recent else None,
                                 "events": dict(self.counts), "collect": round(collected - started, 2),
                                 "train": round(time.time() - collected, 2), "policy_loss": float(policy_loss),
                                 "value_loss": float(value_loss), "entropy": float(entropy), "kl": float(kl),
                                 # Deviation of the advantages before normalizing (how much signal the batch had) and decisions per map.
                                 "adv_std": float(np.std(batch["advantages"])), "maps": dict(self.maps)})
            self.log(f"update {update}: step {self.global_step}, episodes {len(self.finished)}, "
                     f"return {np.mean(recent) if recent else float('nan'):+.3f}, events {self.counts}, "
                     f"collect {collected - started:.1f} s, train {time.time() - collected:.1f} s, "
                     f"loss pi {policy_loss:+.4f} v {value_loss:.4f} ent {entropy:.3f} kl {kl:.4f}")
            reason = stop(update) if stop else None
            if reason:
                return reason
        return None
