// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#pragma once

#include "civilization/politics/ElectionTerm.h"
#include "civilization/politics/GovernmentForm.h"
#include "civilization/politics/LeadershipSuccession.h"
#include "civilization/politics/PluralityElection.h"

#include <optional>
#include <string>
#include <vector>

namespace StonePotatoes {
namespace Civilization {
namespace Politics {

/** The election algorithms currently supported by the installed API. */
enum class ElectionMethod {
    Plurality,
};

/** What to do when the first round ends in a tie. */
enum class ElectionTieBehavior {
    Runoff,
    Unresolved,
};

enum class ElectionCycleStatus {
    Completed,
    RunoffRequired,
    UnresolvedTie,
};

struct ElectionCycleConfig {
    GovernmentFormConfig government{GovernmentForm::Electoral, 48};
    ElectionMethod method = ElectionMethod::Plurality;
    ElectionTieBehavior tieBehavior = ElectionTieBehavior::Runoff;
};

/** Full result of one completed election, including both runoff rounds. */
struct ElectionCycleRecord {
    PluralityElectionResult firstRound;
    std::optional<PluralityElectionResult> runoff;
    PluralityElectionResult finalResult;
    ElectionCycleStatus status = ElectionCycleStatus::Completed;
};

/** Caller-owned persistent state; keep history when saving a civilization. */
struct ElectionCycleState {
    LeadershipState leadership;
    ElectionTermState term;
    std::vector<ElectionCycleRecord> history;
};

struct ElectionCycleRequest {
    ElectionCycleConfig config;
    std::vector<std::string> candidateIds;
    std::vector<std::string> eligibleVoterIds;
    std::vector<ElectionBallot> firstRoundBallots;
    /** Required only after a tied first round when tieBehavior is Runoff. */
    std::optional<std::vector<ElectionBallot>> runoffBallots;
};

struct ElectionCycleResult {
    ElectionCycleStatus status = ElectionCycleStatus::Completed;
    ElectionCycleState state;
    PluralityElectionResult firstRound;
    std::optional<PluralityElectionResult> runoff;
    std::vector<std::string> runoffCandidateIds;
};

/**
 * Run one due electoral term. The game supplies rosters and ballots; this
 * function validates IDs through TallyPluralityBallots and applies only the
 * configured plurality/runoff policy. Runoff ties remain unresolved for the
 * caller. A missing runoff ballot set returns RunoffRequired without changing
 * leadership, term, or history; resubmit the same first-round inputs together
 * with the runoff ballots. Successful cycles reset the configured term clock
 * and append both rounds and the final outcome to state.history.
 *
 * Non-electoral government forms, non-due clocks, mismatched term lengths,
 * malformed rosters/ballots, and unsupported enum values throw
 * std::invalid_argument (with overflow reported as std::overflow_error by the
 * underlying succession/clock primitives).
 */
ElectionCycleResult CompleteElectionCycle(const ElectionCycleState& state,
                                          const ElectionCycleRequest& request);

} // namespace Politics
} // namespace Civilization
} // namespace StonePotatoes
