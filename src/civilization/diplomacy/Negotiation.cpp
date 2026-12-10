// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ArchaonHW
#include "Negotiation.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <stdexcept>

namespace StonePotatoes {
namespace Civilization {
namespace Diplomacy {
namespace {

bool ValidType(TreatyType type) {
    return type == TreatyType::TradePact ||
           type == TreatyType::NonAggressionPact ||
           type == TreatyType::Alliance;
}

bool ValidTerms(const NegotiationOffer& offer) {
    const auto& terms = offer.terms;
    const float values[] = {
        terms.monthlyPaymentFromAToB,
        terms.monthlyPaymentFromBToA,
        terms.breachPenaltyWhenAIsBreacher,
        terms.breachPenaltyWhenBIsBreacher};
    if (!ValidType(offer.type) || offer.proposerFaction == offer.responderFaction ||
        offer.durationMonths == 0) {
        return false;
    }
    return std::all_of(std::begin(values), std::end(values), [](float value) {
        return std::isfinite(value) && value >= 0.0f;
    });
}

void ValidateEvaluationInputs(const NegotiationOffer& offer,
                              const NegotiationResources& resources,
                              const NegotiationPolicy& policy) {
    const double values[] = {
        offer.relationshipOfResponderToProposer,
        offer.policyValueToResponder,
        resources.proposerAvailable,
        resources.responderAvailable,
        policy.weights.relationship,
        policy.weights.policyValue,
        policy.weights.economicBalance,
        policy.weights.durationRisk,
        policy.acceptThreshold,
        policy.counterOfferThreshold,
        policy.counterOfferAdjustmentFraction};
    for (double value : values) {
        if (!std::isfinite(value)) {
            throw std::invalid_argument("negotiation inputs must be finite");
        }
    }
    if (offer.relationshipOfResponderToProposer < -1.0 ||
        offer.relationshipOfResponderToProposer > 1.0 ||
        offer.policyValueToResponder < -1.0 ||
        offer.policyValueToResponder > 1.0 ||
        resources.proposerAvailable < 0.0 || resources.responderAvailable < 0.0 ||
        policy.weights.relationship < 0.0 || policy.weights.policyValue < 0.0 ||
        policy.weights.economicBalance < 0.0 || policy.weights.durationRisk < 0.0 ||
        policy.acceptThreshold < 0.0 || policy.acceptThreshold > 1.0 ||
        policy.counterOfferThreshold < 0.0 ||
        policy.counterOfferThreshold > policy.acceptThreshold ||
        policy.counterOfferAdjustmentFraction <= 0.0 ||
        policy.counterOfferAdjustmentFraction > 1.0 ||
        policy.maximumConsideredDurationMonths == 0) {
        throw std::invalid_argument("negotiation input is outside its valid range");
    }
    const double totalWeight = policy.weights.relationship +
        policy.weights.policyValue + policy.weights.economicBalance +
        policy.weights.durationRisk;
    if (!std::isfinite(totalWeight) || totalWeight <= 0.0) {
        throw std::invalid_argument("negotiation requires a positive finite weight sum");
    }
}

bool ProposerCanMeetTerms(const TreatyTerms& terms,
                          const NegotiationResources& resources) {
    return terms.monthlyPaymentFromAToB <= resources.proposerAvailable &&
           terms.breachPenaltyWhenAIsBreacher <= resources.proposerAvailable;
}

bool ResponderCanMeetTerms(const TreatyTerms& terms,
                           const NegotiationResources& resources) {
    return terms.monthlyPaymentFromBToA <= resources.responderAvailable &&
           terms.breachPenaltyWhenBIsBreacher <= resources.responderAvailable;
}

float CapToResource(double amount, double resource) {
    return static_cast<float>(std::min(
        {amount, resource,
         static_cast<double>(std::numeric_limits<float>::max())}));
}

TreatyTerms MakeCounterTerms(const TreatyTerms& original,
                             const NegotiationResources& resources,
                             double adjustment) {
    TreatyTerms counter = original;
    // Ask the proposer to offer more and ask the responder to pay less.
    counter.monthlyPaymentFromAToB = CapToResource(
        original.monthlyPaymentFromAToB + adjustment *
            std::max(0.0, resources.proposerAvailable -
                              original.monthlyPaymentFromAToB),
        resources.proposerAvailable);
    counter.monthlyPaymentFromBToA = CapToResource(
        original.monthlyPaymentFromBToA * (1.0 - adjustment),
        resources.responderAvailable);
    counter.breachPenaltyWhenAIsBreacher = CapToResource(
        original.breachPenaltyWhenAIsBreacher + adjustment *
            std::max(0.0, resources.proposerAvailable -
                              original.breachPenaltyWhenAIsBreacher),
        resources.proposerAvailable);
    counter.breachPenaltyWhenBIsBreacher = CapToResource(
        original.breachPenaltyWhenBIsBreacher * (1.0 - adjustment),
        resources.responderAvailable);
    return counter;
}

} // namespace

NegotiationResponse EvaluateTreatyOffer(
    const NegotiationOffer& offer, const NegotiationResources& resources,
    const NegotiationPolicy& policy) {
    ValidateEvaluationInputs(offer, resources, policy);
    NegotiationResponse response;
    if (!ValidTerms(offer)) {
        response.primaryReason = NegotiationReason::InvalidTreatyTerms;
        response.reasons.push_back(response.primaryReason);
        return response;
    }

    const double proposerLiability = std::max(
        offer.terms.monthlyPaymentFromAToB,
        offer.terms.breachPenaltyWhenAIsBreacher);
    const double responderLiability = std::max(
        offer.terms.monthlyPaymentFromBToA,
        offer.terms.breachPenaltyWhenBIsBreacher);
    if (proposerLiability > resources.proposerAvailable) {
        response.reasons.push_back(
            NegotiationReason::InsufficientProposerResources);
    }
    if (responderLiability > resources.responderAvailable) {
        response.reasons.push_back(
            NegotiationReason::InsufficientResponderResources);
    }

    const double relation =
        (offer.relationshipOfResponderToProposer + 1.0) * 0.5;
    const double policyValue = (offer.policyValueToResponder + 1.0) * 0.5;
    const double economicScale = std::max(
        {1.0, resources.proposerAvailable, resources.responderAvailable});
    const double netToResponder =
        static_cast<double>(offer.terms.monthlyPaymentFromAToB) -
        static_cast<double>(offer.terms.monthlyPaymentFromBToA);
    const double economic =
        (std::clamp(netToResponder / economicScale, -1.0, 1.0) + 1.0) * 0.5;
    const double durationRisk = 1.0 - std::min(
        static_cast<double>(offer.durationMonths),
        static_cast<double>(policy.maximumConsideredDurationMonths)) /
        policy.maximumConsideredDurationMonths;
    const auto& weights = policy.weights;
    const double totalWeight = weights.relationship + weights.policyValue +
        weights.economicBalance + weights.durationRisk;
    const double score = (relation * weights.relationship +
        policyValue * weights.policyValue + economic * weights.economicBalance +
        durationRisk * weights.durationRisk) / totalWeight;
    response.score = {relation, policyValue, economic, durationRisk, score};

    const bool proposerCanPay = ProposerCanMeetTerms(offer.terms, resources);
    const bool responderCanPay = ResponderCanMeetTerms(offer.terms, resources);
    if (proposerCanPay && responderCanPay && score >= policy.acceptThreshold) {
        response.decision = NegotiationDecision::Accept;
        response.primaryReason = NegotiationReason::AcceptedByPolicy;
        response.reasons.push_back(response.primaryReason);
        return response;
    }

    if (score < policy.counterOfferThreshold) {
        response.decision = NegotiationDecision::Reject;
        response.primaryReason = NegotiationReason::BelowCounterThreshold;
        if (std::find(response.reasons.begin(), response.reasons.end(),
                      response.primaryReason) == response.reasons.end()) {
            response.reasons.push_back(response.primaryReason);
        }
        return response;
    }

    response.decision = NegotiationDecision::CounterOffer;
    if (response.reasons.empty()) {
        response.primaryReason = NegotiationReason::BetterTermsRequested;
        response.reasons.push_back(response.primaryReason);
    } else {
        response.primaryReason = response.reasons.front();
    }
    response.counterTerms = MakeCounterTerms(
        offer.terms, resources, policy.counterOfferAdjustmentFraction);
    const auto& counter = *response.counterTerms;
    const auto& original = offer.terms;
    if (counter.monthlyPaymentFromAToB == original.monthlyPaymentFromAToB &&
        counter.monthlyPaymentFromBToA == original.monthlyPaymentFromBToA &&
        counter.breachPenaltyWhenAIsBreacher ==
            original.breachPenaltyWhenAIsBreacher &&
        counter.breachPenaltyWhenBIsBreacher ==
            original.breachPenaltyWhenBIsBreacher) {
        response.decision = NegotiationDecision::Reject;
        response.counterTerms.reset();
        response.primaryReason = NegotiationReason::NoFeasibleCounterOffer;
        response.reasons.push_back(response.primaryReason);
    }
    return response;
}

} // namespace Diplomacy
} // namespace Civilization
} // namespace StonePotatoes
