export module DevTools.Workbench.Skip.Type;

import std;

export namespace DevTools::Workbench::Skip::Type
{
    // What the bench does with a skip or cancel request (skip.txt, cancel.txt of the exchange folder).
    enum class SkipDecision : std::uint8_t
    {
        // The request names the running match (skip) or scenario (cancel): carry it out.
        Apply,
        // A well formed request for another scenario or match: it is old, so it is dropped.
        Stale,
        // Empty or not the line the request takes: it is dropped.
        Invalid
    };
}