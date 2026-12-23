"""
test_ppo_memory.py
The memory of the policy (PpoConfig.memory, a GRU) and the normalization of the advantages (PpoConfig.adv_norm) of
Agent/artemis/train/ppo.py, over fake environments with no game: a policy that starts from one without memory answers the same, without the
options the update is the one from before, each agent carries its own memory along one round, and the update trains on whole sequences.
"""
import contextlib
import importlib
import json
import os
import sys

import numpy as np
import pytest

from tdump_writer import Repo

torch = pytest.importorskip("torch")
AGENT = os.path.join(Repo(), "Agent")
if AGENT not in sys.path:
    sys.path.insert(0, AGENT)
ppo_module = importlib.import_module("artemis.train.ppo")
Policy, Ppo, PpoConfig = ppo_module.Policy, ppo_module.Ppo, ppo_module.PpoConfig

NVEC = [3, 2, 4]
OBS = 6
# How each round of RoundsEnv ends: (decisions, terminated). A cut one is truncated.
ROUNDS = ((7, True), (12, False), (5, True), (11, False))


class RoundsEnv:
    """Two agents with random observations (always the same ones) and rounds that end as ROUNDS says, one map after the other."""

    def __init__(self):
        self.rng, self.round, self.map_name = np.random.default_rng(1), -1, None

    def _observe(self):
        return {h: self.rng.normal(size=OBS).astype(np.float32) for h in (1, 2)}

    def reset(self):
        self.round, self.t = self.round + 1, 0
        self.map_name = f"Map {self.round % 2}"
        return self._observe(), {}

    def step(self, actions):
        self.t += 1
        length, is_terminated = ROUNDS[self.round % len(ROUNDS)]
        is_over = self.t == length
        return (self._observe(), {h: float(self.rng.normal()) for h in (1, 2)}, {h: is_over and is_terminated for h in (1, 2)},
                {h: is_over and not is_terminated for h in (1, 2)}, {h: {"events": []} for h in (1, 2)})


@pytest.fixture(autouse=True)
def one_thread():
    """These networks are tiny: with more threads torch spends the time sharing the work out."""
    threads = torch.get_num_threads()
    torch.set_num_threads(1)
    yield
    torch.set_num_threads(threads)


class PausedBridge:
    def paused(self):
        return contextlib.nullcontext()


def Make(seed=0, is_loud=True, **options):
    """A Ppo over RoundsEnv. is_loud: the projection of the memory is not zero, so that the memory changes the answers."""
    torch.manual_seed(seed)
    ppo = Ppo(RoundsEnv(), PausedBridge(), OBS, NVEC, PpoConfig(**{"steps": 40, "minibatch": 16, "hidden": 16, **options}), log=lambda line: None)
    if ppo.config.memory and is_loud:
        torch.nn.init.normal_(ppo.policy.recall.weight, std=0.5)
    return ppo


def RowsOfRounds(batch):
    """[[rows of one agent in one round, in order]] of a batch of RoundsEnv (two agents, one row each per decision)."""
    rounds = []
    for agent in (0, 1):
        current = []
        for i in range(agent, len(batch["obs"]), 2):
            current.append(i)
            if batch["dones"][i]:
                rounds.append(current)
                current = []
        rounds.append(current)
    return [r for r in rounds if r]


def Weights(policy):
    return [v.clone() for v in policy.state_dict().values()]


def test_a_policy_with_memory_started_from_one_without_answers_exactly_the_same(tmp_path):
    old = Policy(OBS, NVEC, 16)
    new = Policy(OBS + 2, NVEC, 16, memory=8)
    torch.nn.init.normal_(new.recall.weight)
    torch.save(old.state_dict(), tmp_path / "policy.pt")
    assert new.load_compatible(torch.load(tmp_path / "policy.pt")) == (OBS, OBS + 2)
    obs = torch.randn(50, OBS)
    # The new entries of the obs and the memory say anything: neither is heard yet.
    features, state = new.features(torch.cat([obs, torch.randn(50, 2)], dim=1), torch.randn(50, 8))
    assert torch.equal(new.actor(features), old.actor(old.body(obs))) and torch.equal(new.critic(features), old.critic(old.body(obs)))
    assert torch.equal(new.best(features), old.best(old.body(obs))) and state.shape == (50, 8)


def test_the_silent_memory_starts_to_learn_from_the_first_update():
    ppo = Make(memory=8, sequence=8, is_loud=False)
    gru = ppo.policy.memory.weight_ih_l0.clone()
    ppo.update(ppo.collect())
    assert ppo.policy.recall.weight.abs().max() > 0 and not torch.equal(gru, ppo.policy.memory.weight_ih_l0)


def UpdateBeforeTheMemory(ppo, batch):
    """The update of ppo.py as it was before PpoConfig.memory and adv_norm existed (commit 9e488e1d)."""
    c = ppo.config
    obs = torch.as_tensor(batch["obs"], dtype=torch.float32)
    actions = torch.as_tensor(batch["actions"], dtype=torch.int64)
    old_log_prob, advantages, returns = (torch.as_tensor(batch[k], dtype=torch.float32) for k in ("log_prob", "advantages", "returns"))
    for _ in range(c.epochs):
        order = torch.randperm(len(obs))
        for start in range(0, len(obs), c.minibatch):
            index = order[start:start + c.minibatch]
            _, log_prob, entropy, values = ppo.policy.act(obs[index], actions[index])
            ratio = (log_prob - old_log_prob[index]).exp()
            adv = advantages[index]
            adv = (adv - adv.mean()) / (adv.std() + 1e-8)
            policy_loss = torch.max(-adv * ratio, -adv * ratio.clamp(1 - c.clip, 1 + c.clip)).mean()
            loss = policy_loss + c.value_coef * 0.5 * (values - returns[index]).pow(2).mean() - c.entropy_coef * entropy.mean()
            ppo.optimizer.zero_grad()
            loss.backward()
            torch.nn.utils.clip_grad_norm_(ppo.policy.parameters(), c.max_grad_norm)
            ppo.optimizer.step()


def test_without_memory_the_actions_and_values_are_the_ones_of_the_two_layers_and_the_heads():
    ppo = Make()
    torch.manual_seed(5)
    batch = ppo.collect()
    torch.manual_seed(5)
    for i in range(0, 80, 2):
        # As it was sampled before the memory existed: one draw per branch, in order, for the two agents of the decision.
        with torch.no_grad():
            hidden = ppo.policy.body(torch.as_tensor(batch["obs"][i:i + 2]))
            dists = [torch.distributions.Categorical(logits=l) for l in torch.split(ppo.policy.actor(hidden), NVEC, dim=-1)]
            actions = torch.stack([d.sample() for d in dists], dim=-1)
            log_prob = torch.stack([d.log_prob(a) for d, a in zip(dists, actions.unbind(-1))], dim=-1).sum(-1)
            values = ppo.policy.critic(hidden).squeeze(-1)
        assert np.array_equal(batch["actions"][i:i + 2], actions.numpy()) and batch["log_prob"][i:i + 2].tolist() == log_prob.tolist()
        assert batch["values"][i:i + 2].tolist() == values.tolist()


def test_a_cut_by_another_match_is_worth_the_state_just_played_which_the_memory_does_not_see_twice():
    class MatchCutEnv(RoundsEnv):
        def step(self, actions):
            last = self.last
            obs, rewards, terminated, truncated, infos = super().step(actions)
            if truncated[1]:
                # CtfEnv._cut_by_new_match: no reward and the observations that were already played.
                return last, {h: 0.0 for h in last}, terminated, truncated, {h: {"events": [], "new_match": True} for h in last}
            return obs, rewards, terminated, truncated, infos

        def _observe(self):
            self.last = super()._observe()
            return self.last
    ppo = Make(memory=8)
    ppo.env = MatchCutEnv()
    batch = ppo.collect()
    cut = RowsOfRounds(batch)[1][-1]
    assert batch["rewards"][cut] == pytest.approx(ppo.config.gamma * batch["values"][cut], abs=1e-6) and abs(batch["values"][cut]) > 1e-3


def test_without_the_options_the_network_and_the_update_are_the_ones_from_before():
    assert (PpoConfig().memory, PpoConfig().adv_norm) == (0, "minibatch") and PpoConfig(memory=8).adv_norm == "minibatch"
    now = Make()
    assert set(now.policy.state_dict()) == {f"{layer}.{kind}" for layer in ("body.0", "body.2", "actor", "critic") for kind in ("weight", "bias")}
    for _ in range(3):
        batch = now.collect()
        assert "memory" not in batch and "sequences" not in batch
        now.update(batch)
    before = Make()
    for _ in range(3):
        UpdateBeforeTheMemory(before, before.collect())
    assert all(torch.equal(a, b) for a, b in zip(Weights(now.policy), Weights(before.policy)))


def test_the_memory_of_each_agent_starts_at_zero_in_every_round_and_only_sees_its_own_observations():
    ppo = Make(memory=8, sequence=8)
    batch = ppo.collect()
    rounds = RowsOfRounds(batch)
    # Rounds of 7 (terminated), 12 (truncated), 5 and 11, and the start of the next one, for each of the two agents.
    assert [len(r) for r in rounds] == [7, 12, 5, 11, 5] * 2
    for rows in rounds:
        state = ppo.policy.initial_state(1)
        assert not batch["memory"][rows[0]].any()
        for i in rows:
            assert np.allclose(batch["memory"][i], state[0].numpy(), atol=1e-6)
            with torch.no_grad():
                _, state = ppo.policy.features(torch.as_tensor(batch["obs"][i])[None], state)
        assert np.abs(state.numpy()).max() > 0.01


def test_a_cut_is_worth_the_value_with_the_memory_of_that_moment_and_the_open_round_does_not_move_it():
    whole = Make(memory=8)
    batch = whole.collect()
    halves = Make(memory=8, steps=20)
    first, second = halves.collect(), halves.collect()
    # Closing a batch in the middle of a round asks for a value; the memory goes on as if it had not been asked.
    for key in ("memory", "obs", "actions", "log_prob"):
        assert np.array_equal(batch[key], np.concatenate([first[key], second[key]])), key
    # Same seed, so gamma 0 plays the same: the difference in the reward of the cut is the bootstrap.
    without = Make(memory=8, gamma=0.0).collect()
    cut = RowsOfRounds(batch)[1]
    assert np.array_equal(without["obs"], batch["obs"]) and len(cut) == 12
    env = RoundsEnv()
    env.reset()
    for _ in range(7):
        env.step({})
    env.reset()
    for _ in range(12):
        last = env.step({})[0][1]
    with torch.no_grad():
        _, state = whole.policy.features(torch.as_tensor(batch["obs"][cut])[None], whole.policy.initial_state(1))
        value = float(whole.policy.critic(whole.policy.features(torch.as_tensor(last)[None], state)[0]))
        forgotten = float(whole.policy.critic(whole.policy.features(torch.as_tensor(last)[None], whole.policy.initial_state(1))[0]))
    bootstrap = batch["rewards"][cut[-1]] - without["rewards"][cut[-1]]
    assert bootstrap == pytest.approx(whole.config.gamma * value, abs=1e-5) and abs(value - forgotten) > 1e-3


def test_the_sequences_never_mix_agents_or_rounds_and_each_step_is_trained_once_per_epoch():
    ppo = Make(memory=8, sequence=8)
    batch = ppo.collect()
    expected = [r[i:i + 8] for r in RowsOfRounds(batch) for i in range(0, len(r), 8)]
    assert [s.tolist() for s in batch["sequences"]] == expected
    minibatches = list(ppo._minibatches(len(batch["obs"]), batch["sequences"]))
    assert sorted(torch.cat([index for index, _ in minibatches]).tolist()) == list(range(80))
    # 16 steps = 2 sequences of 8; what is left over is shared out, so no minibatch has less than that.
    assert all(len(sequences) in (2, 3) and torch.equal(index, torch.cat(sequences)) for index, sequences in minibatches)


@pytest.mark.parametrize("sequence", [8, 128])
def test_scoring_by_sequences_before_training_gives_what_was_played_and_the_padding_changes_nothing(sequence):
    ppo = Make(memory=8, sequence=sequence)
    ppo.collect()
    # The second batch starts in the middle of a round, from the memory the first one left.
    batch = ppo.collect()
    assert batch["memory"][0].any()
    obs, actions, memory = torch.as_tensor(batch["obs"]), torch.as_tensor(batch["actions"]), torch.as_tensor(batch["memory"])
    sequences = batch["sequences"]
    assert len({len(s) for s in sequences}) > 1
    with torch.no_grad():
        index = torch.cat(sequences)
        log_prob, entropy, values = ppo._score(obs, actions, memory, index, sequences)
        alone = [ppo._score(obs, actions, memory, s, [s]) for s in sequences]
    assert np.allclose(log_prob.numpy(), batch["log_prob"][index], atol=1e-5) and np.allclose(values.numpy(), batch["values"][index], atol=1e-5)
    for i, together in enumerate((log_prob, entropy, values)):
        assert torch.allclose(together, torch.cat([a[i] for a in alone]), atol=1e-5)


def test_adv_norm_batch_normalizes_once_over_the_update_with_and_without_memory():
    for memory in (0, 8):
        def Trained(adv_norm, minibatch, scale=1.0):
            ppo = Make(memory=memory, sequence=8, adv_norm=adv_norm, minibatch=minibatch, epochs=1)
            batch = ppo.collect()
            batch["advantages"] = batch["advantages"] * scale
            ppo.update(batch)
            return torch.cat([w.flatten() for w in Weights(ppo.policy)])
        # One minibatch with everything: both are the same thing. Small ones: they are not.
        assert torch.allclose(Trained("batch", 1000), Trained("minibatch", 1000), atol=1e-5)
        assert not torch.allclose(Trained("batch", 16), Trained("minibatch", 16), atol=1e-5)
        # The size of the advantages does not matter, as with the minibatches.
        assert torch.allclose(Trained("batch", 16), Trained("batch", 16, scale=8.0), atol=1e-5)


def test_a_minibatch_of_one_step_does_not_break_the_network():
    ppo = Make(memory=8, sequence=1, minibatch=1, steps=3, epochs=1)
    ppo.update(ppo.collect())
    assert all(torch.isfinite(w).all() for w in Weights(ppo.policy))


def test_a_saved_policy_says_its_memory_and_one_that_does_not_fit_raises_a_clear_error(tmp_path):
    saved, path = Policy(OBS, NVEC, 16, memory=8), tmp_path / "policy.pt"
    torch.nn.init.normal_(saved.recall.weight)
    torch.save(saved.state_dict(), path)
    state = torch.load(path)
    assert ppo_module.MemoryOf(state) == 8 and ppo_module.MemoryOf(Policy(OBS, NVEC, 16).state_dict()) == 0
    loaded = Policy(OBS, NVEC, 16, memory=8)
    assert loaded.load_compatible(state) == (OBS, OBS)
    assert all(torch.equal(a, b) for a, b in zip(Weights(saved), Weights(loaded)))
    with pytest.raises(ValueError, match="memory of 8, the policy none: use --memory 8"):
        Policy(OBS, NVEC, 16).load_compatible(state)
    with pytest.raises(ValueError, match="memory of 8, the policy 4"):
        Policy(OBS, NVEC, 16, memory=4).load_compatible(state)
    with pytest.raises(ValueError, match="needs the state of each agent"):
        saved.act(torch.zeros(1, OBS))


def test_options_that_do_not_exist_are_refused():
    for options in ({"adv_norm": "floor"}, {"memory": -1}, {"memory": 8, "sequence": 0}):
        with pytest.raises(ValueError):
            Make(**options)


def test_the_update_row_has_the_deviation_of_the_advantages_and_the_decisions_of_each_map(tmp_path):
    ppo = Make(memory=8, sequence=8)
    batches, collect = [], ppo.collect
    ppo.collect = lambda: batches.append(collect()) or batches[-1]
    ppo.train(2, checkpoint=str(tmp_path / "policy.pt"), metrics=str(tmp_path / "metrics.jsonl"))
    rows = [r for r in map(json.loads, open(tmp_path / "metrics.jsonl")) if r["kind"] == "update"]
    # Rounds of 7, 12, 5, 11 and 5 of 7 decisions: maps 0, 1, 0, 1, 0. Then its other 2, 12, 5, 11, 7 and 3 of 12.
    assert [r["maps"] for r in rows] == [{"Map 0": 17, "Map 1": 23}, {"Map 0": 14, "Map 1": 26}]
    assert [r["adv_std"] for r in rows] == pytest.approx([float(np.std(b["advantages"])) for b in batches])
    assert ppo_module.MemoryOf(torch.load(tmp_path / "policy.pt")) == 8


class SignalEnv:
    """Each agent sees its own signal (-1 or 1) only in the first decision of the round and is paid from 40 decisions later on, in 20 decisions, for
    the action that goes with that signal."""
    AGENTS, FIRST_PAID, LAST = 32, 40, 59

    def __init__(self):
        # right: share of right answers of each round.
        self.rng, self.right = np.random.default_rng(0), []

    def _observe(self):
        obs = np.zeros((self.AGENTS, 3), np.float32)
        obs[:, 0] = self.signal if self.t == 0 else 0.0
        obs[:, 1] = self.t >= self.FIRST_PAID
        obs[:, 2] = 1.0
        return dict(enumerate(obs))

    def reset(self):
        self.t, self.signal, self.answers = 0, self.rng.choice([-1.0, 1.0], self.AGENTS), []
        return self._observe(), {}

    def step(self, actions):
        rewards = {h: 0.0 for h in actions}
        if self.t >= self.FIRST_PAID:
            is_right = {h: (actions[h][0] == 1) == (self.signal[h] > 0) for h in actions}
            rewards = {h: 1.0 if is_right[h] else -1.0 for h in actions}
            self.answers += is_right.values()
        is_over = self.t == self.LAST
        if is_over:
            self.right.append(np.mean(self.answers))
        self.t += 1
        return self._observe(), rewards, {h: is_over for h in actions}, {h: False for h in actions}, {h: {"events": []} for h in actions}


def PlaySignal(memory, updates):
    """Share of right answers in each round of a training on SignalEnv, one round per update, until it is learned or for that many updates."""
    torch.manual_seed(0)
    env = SignalEnv()
    config = PpoConfig(steps=60, minibatch=4096, epochs=8, hidden=16, memory=memory, sequence=64, adv_norm="batch", learning_rate=0.02, entropy_coef=0.0)
    ppo = Ppo(env, PausedBridge(), 3, [2], config, log=lambda line: None)
    while len(env.right) < updates and not (len(env.right) >= 3 and min(env.right[-3:]) > 0.95):
        ppo.update(ppo.collect())
    return env.right


def test_a_signal_seen_40_decisions_earlier_is_only_used_with_memory():
    assert min(PlaySignal(memory=16, updates=60)[-3:]) > 0.95
    assert 0.4 < np.mean(PlaySignal(memory=0, updates=15)[-10:]) < 0.6
