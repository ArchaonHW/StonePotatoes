// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#include "ElectionCycle.h"

#include <algorithm>
#include <stdexcept>

namespace StonePotatoes {
namespace Civilization {
namespace Politics {
namespace {

bool HasWinner(const PluralityElectionResult& result) {
    return result.winnerCandidateId.has_value();
}

} // namespace

ElectionCycleResult CompleteElectionCycle(const ElectionCycleState& state,
                                          const ElectionCycleRequest& request) {
    const auto rules = BuildGovernmentRules(request.config.government);
    if (rules.form != GovernmentForm::Electoral ||
        rules.successionMethod != SuccessionMethod::Election ||
        !rules.leadershipTermMonths.has_value()) {
        throw std::invalid_argument(
            "election cycle requires a government with an electoral term");
    }
    if (request.config.method != ElectionMethod::Plurality) {
        throw std::invalid_argument("unsupported election method");
    }
    if (request.config.tieBehavior != ElectionTieBehavior::Runoff &&
        request.config.tieBehavior != ElectionTieBehavior::Unresolved) {
        throw std::invalid_argument("unsupported election tie behavior");
    }
    if (state.leadership.officeHolderId.empty() ||
        state.leadership.termNumber == 0) {
        throw std::invalid_argument("election cycle requires a valid incumbent");
    }
    if (state.term.termLengthMonths != *rules.leadershipTermMonths ||
        state.term.monthsServed != state.term.termLengthMonths ||
        !state.term.electionDue) {
        throw std::invalid_argument(
            "election cycle requires a due clock matching the government term");
    }

    const auto firstRound = TallyPluralityBallots(
        request.candidateIds, request.eligibleVoterIds,
        request.firstRoundBallots);
    ElectionCycleResult result;
    result.state = state;
    result.firstRound = firstRound;

    const PluralityElectionResult* finalResult = &result.firstRound;
    if (!HasWinner(firstRound)) {
        if (request.config.tieBehavior == ElectionTieBehavior::Unresolved) {
            if (request.runoffBallots.has_value()) {
                throw std::invalid_argument(
                    "runoff ballots supplied when tie policy is unresolved");
            }
            result.status = ElectionCycleStatus::UnresolvedTie;
        } else {
            result.runoffCandidateIds = firstRound.tiedCandidates;
            if (!request.runoffBallots.has_value()) {
                result.status = ElectionCycleStatus::RunoffRequired;
                return result;
            }
            const auto runoff = TallyPluralityBallots(
                result.runoffCandidateIds, request.eligibleVoterIds,
                *request.runoffBallots);
            result.runoff = runoff;
            finalResult = &*result.runoff;
            if (!HasWinner(runoff)) {
                result.status = ElectionCycleStatus::UnresolvedTie;
            }
        }
    } else if (request.runoffBallots.has_value()) {
        throw std::invalid_argument(
            "runoff ballots supplied without a first-round tie");
    }

    if (HasWinner(*finalResult)) {
        LeadershipSuccessionRequest successionRequest;
        successionRequest.method = rules.successionMethod;
        successionRequest.electionResult = *finalResult;
        const auto succession =
            ResolveLeadershipSuccession(state.leadership, successionRequest);
        if (!succession.resolved) {
            // A valid tally winner must resolve through electoral succession.
            throw std::logic_error("winning election did not resolve succession");
        }
        result.state.leadership = succession.state;
        result.state.term = BeginElectionTerm({*rules.leadershipTermMonths});
        result.status = ElectionCycleStatus::Completed;
    }

    result.state.history.push_back(
        {result.firstRound, result.runoff, *finalResult, result.status});
    return result;
}

} // namespace Politics
} // namespace Civilization
} // namespace StonePotatoes
