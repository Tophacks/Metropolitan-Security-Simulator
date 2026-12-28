// SPDX-License-Identifier: Apache-2.0
// Extension point for richer character models (for example a CognitiveEngine adapter).
//
// Contract: `bias` must be a pure function of its arguments, so that replays stay exact. Anything slower, random or remote (a
// language model, an HTTP service) must not be called from here; it sends its suggestion as an AdviseOfficial command, which is
// recorded.
#pragma once
#include "World/World.h"

namespace metro {

/// Options a commander weighs each month. Values are stored in saves: append only.
enum class Option : int {
    HoldCourse,
    RequestFunding,
    TrainingProgramme,
    CommunityOutreach,
    PatrolSurge,
    InternalReview,
    ProposeReform,
    FleetOverhaul,
    BuildTies,
    ExpandFleet,
    RecruitmentDrive,
    WelfareProgramme,
    JointOperation,
    Count
};
constexpr const char* kOptionNames[] = {"hold_course",    "request_funding", "training_programme", "community_outreach",
                                        "patrol_surge",   "internal_review", "propose_reform",     "fleet_overhaul",
                                        "build_ties",     "expand_fleet",    "recruitment_drive",  "welfare_programme",
                                        "joint_operation"};
constexpr double kMaxBias = 0.15; ///< outside models can tip a close call but not overrule the situation

class CognitionProvider {
  public:
    virtual ~CognitionProvider() = default;
    virtual double bias(const Official& official, const Agency& agency, Option option) const = 0;
    /// Asked only about officers the Director follows as important characters. Same contract and the same cap.
    virtual double officerBias(const Person&, const Officer&, Activity) const { return 0; }
};

} // namespace metro
