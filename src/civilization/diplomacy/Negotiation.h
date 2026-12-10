// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#pragma once

#include "civilization/diplomacy/TreatyLedger.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace StonePotatoes {
namespace Civilization {
namespace Diplomacy {

enum class NegotiationDecision : std::uint8_t {
    Accept,
    Reject,
    CounterOffer,
};

enum class NegotiationReason : std::uint8_t {
    AcceptedByPolicy,
    BelowCounterThreshold,
    BetterTermsRequested,
    InvalidTreatyTerms,
    InsufficientProposerResources,
    InsufficientResponderResources,
    NoFeasibleCounterOffer,
};

struct NegotiationOffer {
    TreatyType type = TreatyType::TradePact;
    /** TreatyTerms A-to-B fields map to proposer-to-responder. */
    std::uint32_t proposerFaction = 0;
    std::uint32_t responderFaction = 1;
    std::uint32_t durationMonths = 1;
    TreatyTerms terms;
    double relationshipOfResponderToProposer = 0.0;
    /** Nonfinancial game policy value, normalized to [-1, 1]. */
    double policyValueToResponder = 0.0;
};

struct NegotiationResources {
    double proposerAvailable = 0.0;
    double responderAvailable = 0.0;
};

struct NegotiationPolicyWeights {
    double relationship = 1.0;
    double policyValue = 1.0;
    double economicBalance = 1.0;
    double durationRisk = 0.0;
};

struct NegotiationPolicy {
    NegotiationPolicyWeights weights;
    double acceptThreshold = 0.65;
    double counterOfferThreshold = 0.35;
    double counterOfferAdjustmentFraction = 0.25;
    std::uint32_t maximumConsideredDurationMonths = 120;
};

struct NegotiationScoreBreakdown {
    double relationship = 0.0;
    double policyValue = 0.0;
    double economicBalance = 0.0;
    double durationRisk = 0.0;
    double weightedTotal = 0.0;
};

struct NegotiationResponse {
    NegotiationDecision decision = NegotiationDecision::Reject;
    NegotiationReason primaryReason = NegotiationReason::InvalidTreatyTerms;
    std::vector<NegotiationReason> reasons;
    NegotiationScoreBreakdown score;
    /** Present only for CounterOffer; validate/sign through TreatyLedger. */
    std::optional<TreatyTerms> counterTerms;
};

/**
 * Evaluate a deterministic treaty offer from the responder's perspective.
 * Invalid contract terms are rejected with a reason code. Relationship,
 * policy value, resources, and weights are caller-supplied; no AI/network
 * service is used. An Accept result is only produced for terms that pass the
 * TreatyLedger's finite/nonnegative/duration/faction checks and whose monthly
 * payments and breach liabilities fit each party's current resource budget.
 */
NegotiationResponse EvaluateTreatyOffer(
    const NegotiationOffer& offer, const NegotiationResources& resources,
    const NegotiationPolicy& policy);

} // namespace Diplomacy
} // namespace Civilization
} // namespace StonePotatoes
