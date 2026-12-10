// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#include "civilization/diplomacy/Negotiation.h"

#include <cmath>
#include <stdexcept>

using namespace StonePotatoes::Civilization::Diplomacy;

namespace {

NegotiationOffer BaseOffer() {
    NegotiationOffer offer;
    offer.type = TreatyType::TradePact;
    offer.proposerFaction = 2;
    offer.responderFaction = 7;
    offer.durationMonths = 6;
    offer.terms = {5.0f, 1.0f, 10.0f, 5.0f};
    offer.relationshipOfResponderToProposer = 0.8;
    offer.policyValueToResponder = 0.5;
    return offer;
}

} // namespace

int main() {
    NegotiationPolicy policy;
    const auto offer = BaseOffer();
    const auto accepted = EvaluateTreatyOffer(
        offer, {100.0, 100.0}, policy);
    const auto acceptedAgain = EvaluateTreatyOffer(
        offer, {100.0, 100.0}, policy);
    if (accepted.decision != NegotiationDecision::Accept ||
        accepted.primaryReason != NegotiationReason::AcceptedByPolicy ||
        std::fabs(accepted.score.weightedTotal -
                  acceptedAgain.score.weightedTotal) > 1e-12) {
        return 1;
    }
    TreatyLedger acceptedLedger;
    if (!acceptedLedger.Sign(offer.type, offer.proposerFaction,
                             offer.responderFaction, offer.durationMonths,
                             offer.terms)) {
        return 2;
    }

    auto rejectedOffer = offer;
    rejectedOffer.relationshipOfResponderToProposer = -1.0;
    rejectedOffer.policyValueToResponder = -1.0;
    NegotiationPolicy rejectPolicy;
    rejectPolicy.weights = {1.0, 0.0, 0.0, 0.0};
    rejectPolicy.counterOfferThreshold = 0.2;
    const auto rejected = EvaluateTreatyOffer(
        rejectedOffer, {100.0, 100.0}, rejectPolicy);
    if (rejected.decision != NegotiationDecision::Reject ||
        rejected.primaryReason != NegotiationReason::BelowCounterThreshold ||
        rejected.counterTerms.has_value()) {
        return 3;
    }

    auto resourceConstrained = offer;
    resourceConstrained.relationshipOfResponderToProposer = 0.2;
    resourceConstrained.policyValueToResponder = 0.0;
    resourceConstrained.terms = {8.0f, 10.0f, 12.0f, 6.0f};
    NegotiationPolicy counterPolicy;
    counterPolicy.weights = {1.0, 1.0, 1.0, 0.0};
    counterPolicy.acceptThreshold = 0.7;
    counterPolicy.counterOfferThreshold = 0.2;
    const auto counter = EvaluateTreatyOffer(
        resourceConstrained, {4.0, 2.0}, counterPolicy);
    if (counter.decision != NegotiationDecision::CounterOffer ||
        !counter.counterTerms.has_value() ||
        counter.primaryReason !=
            NegotiationReason::InsufficientProposerResources ||
        counter.counterTerms->monthlyPaymentFromAToB > 4.0f ||
        counter.counterTerms->monthlyPaymentFromBToA > 2.0f ||
        counter.counterTerms->breachPenaltyWhenAIsBreacher > 4.0f ||
        counter.counterTerms->breachPenaltyWhenBIsBreacher > 2.0f) {
        return 4;
    }
    TreatyLedger counterLedger;
    if (!counterLedger.Sign(resourceConstrained.type,
                            resourceConstrained.proposerFaction,
                            resourceConstrained.responderFaction,
                            resourceConstrained.durationMonths,
                            *counter.counterTerms)) {
        return 5;
    }

    auto invalid = offer;
    invalid.terms.monthlyPaymentFromAToB = -1.0f;
    const auto invalidResponse = EvaluateTreatyOffer(
        invalid, {100.0, 100.0}, policy);
    if (invalidResponse.decision != NegotiationDecision::Reject ||
        invalidResponse.primaryReason != NegotiationReason::InvalidTreatyTerms ||
        invalidResponse.counterTerms.has_value()) {
        return 6;
    }

    bool invalidWeightsRejected = false;
    try {
        NegotiationPolicy invalidPolicy;
        invalidPolicy.weights = {0.0, 0.0, 0.0, 0.0};
        (void)EvaluateTreatyOffer(offer, {100.0, 100.0}, invalidPolicy);
    } catch (const std::invalid_argument&) {
        invalidWeightsRejected = true;
    }
    if (!invalidWeightsRejected) return 7;
    return 0;
}
