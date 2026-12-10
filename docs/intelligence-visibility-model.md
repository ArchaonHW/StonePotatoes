# Civilization intelligence visibility

`StonePotatoes::Civilization::Intelligence` provides a deterministic,
caller-owned `IntelLedgerState` for observations about a civilization, region,
or other game-defined target. Records contain stable IDs for the record,
source, target, information type, the observation turn, and confidence in
`[0,1]`. IDs and information types are opaque to the engine.

```cpp
#include <civilization/intelligence/IntelLedger.h>

using namespace StonePotatoes::Civilization::Intelligence;

auto ledger = BeginIntelLedger();
ledger = RecordIntel(ledger,
    {"report-1", "scout-a", "region-west", 0, 0.8, "population"});
ledger = AdvanceIntelLedger(ledger, 2, {0.5}); // half confidence per turn

IntelVisibilityPolicy policy;
policy.allowedSourceIds = {"scout-a"};
policy.allowedTargetIds = {"region-west"};
policy.allowedInformationTypes = {"population"};
policy.minimumConfidence = 0.1;
policy.maximumAgeTurns = 3;
const auto visible = QueryVisibleIntel(ledger, policy);
```

Each turn applies `confidence *= confidenceMultiplierPerTurn^elapsedTurns`,
where the multiplier must be finite and in `[0,1]`. Updates cannot move the
ledger clock backward; observations cannot come from after its current turn.
Records are stored and returned in record-ID order. Query results must match
all three allowlists and the minimum confidence. Empty allowlists match
nothing. When `maximumAgeTurns` is set, records older than the limit are
excluded unless `includeStale` is true, in which case they are returned with
`stale = true` and their age in turns. The age limit is strict: an observation
exactly at the limit is still current.

The model stores no network connections, credentials, encryption keys, or
automatic collection. The caller owns the ledger and the allowlists. Visibility
policies are a local query filter, not a transport or server-side
authorization mechanism; networked games must enforce access on their trusted
server and protect data in transit/storage themselves. `confidence` supplied
when inserting a record is the caller's current estimate; `observedTurn`
preserves when the underlying information was collected.
