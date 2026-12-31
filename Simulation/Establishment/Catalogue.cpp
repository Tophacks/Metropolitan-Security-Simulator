// SPDX-License-Identifier: Apache-2.0
#include "Establishment/Catalogue.h"

namespace metro::est {

Carry carry(Category c) {
    static constexpr Carry table[] = {
        {"hip_r", "hand_r", 1, 3},          // sidearm
        {"back", "hand_r", 0.4, 6},         // patrol rifle
        {"chest_front", "hand_r", 1, 6},    // carbine
        {"back", "hand_r", 0.25, 9},        // precision rifle
        {"back", "hand_r", 0.25, 9},        // shotgun
        {"hip_l", "hand_r", 0.6, 4},        // conducted-energy device
        {"belt_l", "hand_r", 1, 5},         // baton
        {"belt_r", "hand_r", 1, 6},         // irritant spray
        {"chest", nullptr, 1, 0},           // body armour
        {"chest", nullptr, 1, 2},           // specialist armour
        {"head", nullptr, 1, 2},            // helmet
        {"back_flat", "forearm_l", 0.4, 5}, // shield
        {"head", nullptr, 1, 7},            // eye protection
        {"head", nullptr, 1, 4},            // respirator
        {"shoulder_l", "hand_l", 1, 0},     // radio
        {"sternum", nullptr, 1, 3},         // body camera
        {"belt_back", "hand_r", 1, 4},      // restraints
        {"belt_l2", "hand_l", 1, 6},        // flashlight
        {"back_low", "grip_l", 0.5, 1},     // medical kit
        {"chest_r", "hand_r", 0.3, 9},      // binoculars
        {"pack", "grip_l", 0.4, 4},         // rescue equipment
        {"ground", nullptr, 0.1, 8},        // hazard robot
        {"pack", "grip_l", 0.15, 7},        // communications set
        {"back", "hand_r", 0.3, 7},         // less-lethal launcher
        {"ground", nullptr, 0.2, 7},        // observation drone, kept in the van
        {"ground", nullptr, 0.2, 7},        // inspection robot, likewise
        {"head", nullptr, 1, 5},            // communication headset
        {"belt_r", "grip_l", 0.3, 3},       // trauma kit
        {"head", nullptr, 0.5, 8},          // helmet optic
    };
    static_assert(sizeof table / sizeof *table == kCategories);
    return table[static_cast<int>(c)];
}

const DivisionFacts& facts(DivisionKind k) {
    constexpr int car = static_cast<int>(VehicleKind::PatrolCar), plain = static_cast<int>(VehicleKind::UnmarkedCar),
                  armoured = static_cast<int>(VehicleKind::ArmouredResponse), suv = static_cast<int>(VehicleKind::Suv),
                  boat = static_cast<int>(VehicleKind::PatrolBoat);
    using C = Capability;
    static constexpr DivisionFacts table[] = {
        {"General Patrol", 4, 60, 0.1, 0, C::Count, car, false},
        {"Traffic Enforcement", 3, 90, 0.2, 40000, C::Patrol, car, false},
        {"Criminal Investigations", 3, 140, 0.45, 60000, C::Investigation, plain, false},
        {"Emergency Response Team", 4, 420, 0.8, 190000, C::Tactical, armoured, true},
        {"Public Order", 4, 170, 0.45, 90000, C::Patrol, suv, true},
        {"Crisis Negotiation", 3, 150, 0.6, 35000, C::Patrol, plain, false},
        {"K9", 3, 260, 0.5, 70000, C::Patrol, suv, false},
        {"Air Support", 5, 1900, 0.75, 650000, C::Patrol, -1, true},
        {"Marine Operations", 4, 380, 0.5, 120000, C::Marine, boat, true},
        {"Explosive Ordnance Disposal", 3, 520, 0.9, 260000, C::Tactical, armoured, true},
        {"Search and Rescue", 4, 240, 0.5, 90000, C::Count, suv, true},
        {"Cybercrime", 3, 330, 0.7, 110000, C::Investigation, -1, false},
        {"Financial Crime", 3, 210, 0.65, 60000, C::Investigation, -1, false},
        {"Organised Crime Investigations", 3, 280, 0.7, 90000, C::Investigation, plain, false},
        {"Forensic Services", 3, 400, 0.7, 150000, C::Investigation, plain, false},
        {"Protective Services", 3, 260, 0.5, 80000, C::Protective, suv, false},
        {"Professional Standards", 2, 120, 0.4, 25000, C::Count, -1, false},
        {"Training and Recruitment", 2, 160, 0.35, 45000, C::Count, -1, false},
        {"Tactical Medical Support", 4, 230, 0.6, 95000, C::Medical, static_cast<int>(VehicleKind::Ambulance), true},
        {"Armoured Rescue", 4, 300, 0.6, 210000, C::Tactical, static_cast<int>(VehicleKind::ArmouredRescue), true},
        {"Technical Support", 3, 280, 0.65, 130000, C::Tactical, static_cast<int>(VehicleKind::SupportVan), true},
    };
    static_assert(sizeof table / sizeof *table == kDivisionKinds);
    return table[static_cast<int>(k)];
}

int vehicleFor(DivisionKind k, bool modern) {
    return modern && k == DivisionKind::Negotiation ? static_cast<int>(VehicleKind::SupportVan) : facts(k).vehicle;
}

std::vector<Need> loadout(DivisionKind k, bool armed, bool modern) {
    using C = Category;
    std::vector<Need> n{{C::Radio, 1}, {C::Flashlight, 1}, {C::MedicalKit, carry(C::MedicalKit).personal}};
    const auto add = [&](std::initializer_list<C> list) {
        for (C c : list) n.push_back({c, carry(c).personal});
    };
    if (!armed) { // rescue, medical and intelligence services carry no weapons
        add({C::Helmet, C::EyeProtection, C::Respirator});
        if (k == DivisionKind::SearchRescue) add({C::RescueSet, C::Binoculars, C::CommsSet});
        if (k == DivisionKind::TacticalMedical) add({C::BodyArmour, C::TraumaKit, C::Headset});
        return n;
    }
    const bool desk = k == DivisionKind::Cybercrime || k == DivisionKind::FinancialCrime ||
                      k == DivisionKind::ProfessionalStandards || k == DivisionKind::TrainingRecruitment ||
                      k == DivisionKind::Forensics;
    if (desk) {
        add({C::Restraints});
        if (k == DivisionKind::Forensics) add({C::EyeProtection, C::Respirator});
        if (k == DivisionKind::Cybercrime) add({C::CommsSet});
        return n;
    }
    add({C::Sidearm, C::BodyCamera, C::Restraints});
    switch (k) {
    case DivisionKind::EmergencyResponse:
        add({C::SpecialistArmour, C::Helmet, C::Carbine, C::PrecisionRifle, C::Shield, C::EyeProtection, C::Respirator,
             C::ConductedDevice, C::CommsSet});
        break;
    case DivisionKind::HazardDisposal:
        add({C::SpecialistArmour, C::Helmet, C::EyeProtection, C::HazardRobot, C::CommsSet});
        break;
    case DivisionKind::PublicOrder:
        add({C::BodyArmour, C::Helmet, C::Shield, C::Baton, C::EyeProtection, C::IrritantSpray, C::CommsSet});
        break;
    case DivisionKind::GeneralPatrol:
        add({C::BodyArmour, C::Baton, C::ConductedDevice, C::IrritantSpray, C::PatrolRifle});
        break;
    case DivisionKind::Traffic:
        add({C::BodyArmour, C::Baton, C::ConductedDevice});
        break;
    case DivisionKind::Canine:
        add({C::BodyArmour, C::ConductedDevice, C::Binoculars});
        break;
    case DivisionKind::AirSupport:
        add({C::Helmet, C::Binoculars, C::CommsSet, C::RescueSet});
        break;
    case DivisionKind::Marine:
        add({C::BodyArmour, C::Binoculars, C::RescueSet, C::Shotgun});
        break;
    case DivisionKind::SearchRescue:
        add({C::Helmet, C::RescueSet, C::Binoculars, C::CommsSet});
        break;
    case DivisionKind::Protection:
        add({C::BodyArmour, C::Carbine, C::Binoculars, C::CommsSet});
        break;
    case DivisionKind::OrganisedCrime:
        add({C::BodyArmour, C::Shotgun, C::Binoculars});
        break;
    case DivisionKind::ArmouredRescue:
        add({C::SpecialistArmour, C::Helmet, C::Shield, C::EyeProtection, C::TraumaKit, C::Headset, C::RescueSet});
        break;
    case DivisionKind::TechnicalSupport:
        add({C::BodyArmour, C::Helmet, C::ObservationDrone, C::InspectionRobot, C::Headset, C::CommsSet});
        break;
    default:
        add({C::BodyArmour, C::ConductedDevice});
        break;
    }
    if (modern && k == DivisionKind::EmergencyResponse) add({C::Headset, C::HelmetOptic, C::LessLethalLauncher, C::TraumaKit});
    if (modern && k == DivisionKind::PublicOrder) add({C::LessLethalLauncher});
    if (modern && k == DivisionKind::Negotiation) add({C::Headset, C::CommsSet});
    if (modern && k == DivisionKind::GeneralPatrol) n.push_back({C::Shotgun, 0.08});
    return n;
}

double relevance(DivisionKind k, const std::string& type) {
    struct Row {
        const char* type;
        DivisionKind kind;
        double weight;
    };
    using D = DivisionKind;
    static constexpr Row rows[] = {
        {"traffic_collision", D::Traffic, 0.9},
        {"traffic_collision", D::GeneralPatrol, 0.5},
        {"medical_emergency", D::GeneralPatrol, 0.3},
        {"fire", D::Forensics, 0.3},
        {"fire", D::SearchRescue, 0.6},
        {"peaceful_demonstration", D::PublicOrder, 0.5},
        {"peaceful_demonstration", D::Negotiation, 0.6},
        {"peaceful_demonstration", D::GeneralPatrol, 0.4},
        {"civil_disturbance", D::PublicOrder, 1.0},
        {"civil_disturbance", D::Negotiation, 0.5},
        {"civil_disturbance", D::Canine, 0.3},
        {"property_crime", D::Investigations, 0.8},
        {"property_crime", D::Forensics, 0.5},
        {"property_crime", D::Cybercrime, 0.5},
        {"property_crime", D::FinancialCrime, 0.5},
        {"property_crime", D::Canine, 0.3},
        {"property_crime", D::GeneralPatrol, 0.4},
        {"violent_crime", D::Investigations, 0.7},
        {"violent_crime", D::OrganisedCrime, 0.6},
        {"violent_crime", D::Forensics, 0.5},
        {"violent_crime", D::Canine, 0.4},
        {"violent_crime", D::GeneralPatrol, 0.4},
        {"armed_incident", D::EmergencyResponse, 1.0},
        {"armed_incident", D::Negotiation, 0.8},
        {"armed_incident", D::AirSupport, 0.3},
        {"security_threat", D::HazardDisposal, 1.0},
        {"security_threat", D::EmergencyResponse, 0.6},
        {"security_threat", D::OrganisedCrime, 0.4},
        {"security_threat", D::Cybercrime, 0.4},
        {"security_threat", D::Protection, 0.5},
        {"storm_damage", D::SearchRescue, 0.7},
        {"infrastructure_failure", D::Traffic, 0.5},
        {"infrastructure_failure", D::SearchRescue, 0.4},
        {"missing_person", D::SearchRescue, 1.0},
        {"missing_person", D::Canine, 0.7},
        {"missing_person", D::AirSupport, 0.6},
        {"vessel_distress", D::Marine, 1.0},
        {"vessel_distress", D::AirSupport, 0.5},
        {"armed_incident", D::TacticalMedical, 0.6},
        {"violent_crime", D::TacticalMedical, 0.4},
        {"armed_incident", D::ArmouredRescue, 0.7},
        {"civil_disturbance", D::ArmouredRescue, 0.3},
        {"armed_incident", D::TechnicalSupport, 0.6},
        {"security_threat", D::TechnicalSupport, 0.7},
        {"missing_person", D::TechnicalSupport, 0.3},
    };
    for (const Row& r : rows)
        if (r.kind == k && type == r.type) return r.weight;
    return 0;
}

const PhilosophyFacts& facts(Philosophy p) {
    // Weights: confidence, morale, retention, budget, training, availability, outcomes, conduct, civilian safety, equipment,
    // cooperation, stability. Split: equipment, maintenance, training, welfare.
    static constexpr PhilosophyFacts table[] = {
        {"Steward",
         "Balance the books first, look after what we own and replace it on schedule.",
         {0.8, 0.8, 1.0, 1.8, 0.9, 1.2, 0.9, 0.9, 0.8, 1.4, 0.7, 1.1},
         {0.20, 0.45, 0.20, 0.15},
         0.9,
         0.2,
         0.3},
        {"Expansionist",
         "Build the specialist units this city lacks and grow the service.",
         {0.9, 0.7, 0.8, 0.5, 1.1, 1.2, 1.5, 0.7, 1.0, 1.2, 0.7, 0.6},
         {0.50, 0.10, 0.30, 0.10},
         0.2,
         0.8,
         0.9},
        {"Community guardian",
         "Earn trust street by street; every decision starts with the people we serve.",
         {1.8, 1.0, 0.9, 0.8, 0.9, 0.8, 1.0, 1.4, 1.6, 0.7, 1.0, 0.8},
         {0.18, 0.22, 0.30, 0.30},
         0.5,
         0.35,
         0.5},
        {"Reformer",
         "Open the files, raise the standard and change what does not work.",
         {1.2, 0.8, 0.8, 0.9, 1.5, 0.8, 1.0, 1.8, 1.2, 0.8, 1.0, 0.5},
         {0.17, 0.20, 0.43, 0.20},
         0.5,
         0.6,
         1.0},
        {"Traditionalist",
         "Protect what has always worked, stand by our people and avoid upheaval.",
         {0.8, 1.5, 1.4, 1.0, 0.8, 1.0, 1.0, 0.7, 0.8, 0.9, 0.5, 1.8},
         {0.22, 0.28, 0.15, 0.35},
         0.6,
         0.15,
         0.05},
        {"Operator",
         "Be ready, arrive first and finish the job.",
         {0.7, 0.9, 0.8, 0.6, 1.3, 1.6, 1.8, 0.7, 1.1, 1.4, 0.8, 0.7},
         {0.36, 0.22, 0.32, 0.10},
         0.35,
         0.65,
         0.5},
    };
    static_assert(sizeof table / sizeof *table == kPhilosophies);
    return table[static_cast<int>(p)];
}

std::vector<ItemModel> defaultModels() {
    using C = Category;
    // key, name, maker, category, cost, upkeep, weight, durability, training, authorisation, quality, asset
    // Makers and models are invented for this game. Numbers are balanced for play and describe no real product.
    return {
        {"aldane_p4", "Aldane P4", "Aldane Works", C::Sidearm, 1450, 130, 1.0, 8, 0.10, 1, 0.55, "sidearm_aldane_p4"},
        {"corvane_s9", "Corvane S9", "Corvane", C::Sidearm, 2300, 170, 0.9, 10, 0.15, 1, 0.72, "sidearm_corvane_s9"},
        {"tarnfield_warden", "Tarnfield Warden", "Tarnfield Arms", C::PatrolRifle, 4200, 310, 3.2, 9, 0.35, 1, 0.60,
         "rifle_tarnfield_warden"},
        {"corvane_r2", "Corvane R2", "Corvane", C::PatrolRifle, 6100, 380, 2.9, 11, 0.40, 1, 0.76, "rifle_corvane_r2"},
        {"aldane_k7", "Aldane K7", "Aldane Works", C::Carbine, 5600, 420, 2.6, 8, 0.50, 2, 0.66, "carbine_aldane_k7"},
        {"hexley_strand", "Hexley Strand", "Hexley Dynamics", C::Carbine, 8900, 520, 2.4, 9, 0.55, 2, 0.82,
         "carbine_hexley_strand"},
        {"tarnfield_longview", "Tarnfield Longview", "Tarnfield Arms", C::PrecisionRifle, 12800, 700, 4.8, 12, 0.70, 2, 0.78,
         "precision_tarnfield_longview"},
        {"tarnfield_bulwark", "Tarnfield Bulwark", "Tarnfield Arms", C::Shotgun, 3100, 210, 3.4, 12, 0.35, 1, 0.58,
         "shotgun_tarnfield_bulwark"},
        {"lumenar_arc", "Lumenar Arc", "Lumenar", C::ConductedDevice, 2600, 260, 0.6, 5, 0.25, 1, 0.64, "device_lumenar_arc"},
        {"lumenar_arc_2", "Lumenar Arc II", "Lumenar", C::ConductedDevice, 3700, 310, 0.5, 6, 0.25, 1, 0.78,
         "device_lumenar_arc2"},
        {"greywell_baton", "Greywell Extending Baton", "Greywell", C::Baton, 240, 12, 0.6, 9, 0.10, 1, 0.50, "baton_greywell"},
        {"fenwick_mist", "Fenwick Mist", "Fenwick Safety", C::IrritantSpray, 90, 60, 0.3, 2, 0.10, 1, 0.45, "spray_fenwick_mist"},
        {"greywell_vest", "Greywell Shift Vest", "Greywell", C::BodyArmour, 2100, 140, 3.0, 5, 0, 0, 0.50,
         "armour_greywell_shift"},
        {"orrin_guardian", "Orrin Guardian", "Orrin Protective", C::BodyArmour, 3500, 190, 2.6, 6, 0, 0, 0.68,
         "armour_orrin_guardian"},
        {"orrin_bastion", "Orrin Bastion", "Orrin Protective", C::SpecialistArmour, 9800, 560, 6.5, 6, 0.40, 2, 0.82,
         "armour_orrin_bastion"},
        {"hexley_carapace", "Hexley Carapace", "Hexley Dynamics", C::SpecialistArmour, 14500, 780, 5.6, 7, 0.45, 2, 0.93,
         "armour_hexley_carapace"},
        {"fenwick_dome", "Fenwick Dome", "Fenwick Safety", C::Helmet, 780, 50, 1.4, 7, 0, 0, 0.52, "helmet_fenwick_dome"},
        {"orrin_crest", "Orrin Crest", "Orrin Protective", C::Helmet, 1900, 90, 1.2, 8, 0, 0, 0.74, "helmet_orrin_crest"},
        {"orrin_rampart", "Orrin Rampart", "Orrin Protective", C::Shield, 2700, 120, 5.0, 7, 0.20, 1, 0.70,
         "shield_orrin_rampart"},
        {"fenwick_buckler", "Fenwick Round", "Fenwick Safety", C::Shield, 1200, 60, 3.0, 6, 0.15, 1, 0.50,
         "shield_fenwick_round"},
        {"fenwick_clearline", "Fenwick Clearline", "Fenwick Safety", C::EyeProtection, 160, 14, 0.2, 3, 0, 0, 0.55,
         "goggles_fenwick_clearline"},
        {"fenwick_breather", "Fenwick Breather", "Fenwick Safety", C::Respirator, 640, 90, 0.8, 5, 0.10, 0, 0.55,
         "respirator_fenwick"},
        {"hexley_aerie", "Hexley Aerie", "Hexley Dynamics", C::Respirator, 1500, 130, 0.7, 7, 0.10, 0, 0.75,
         "respirator_hexley_aerie"},
        {"brightmoor_link", "Brightmoor Link", "Brightmoor", C::Radio, 1300, 150, 0.6, 6, 0, 0, 0.52, "radio_brightmoor_link"},
        {"lumenar_chorus", "Lumenar Chorus", "Lumenar", C::Radio, 2700, 210, 0.5, 8, 0, 0, 0.74, "radio_lumenar_chorus"},
        {"brightmoor_witness", "Brightmoor Witness", "Brightmoor", C::BodyCamera, 900, 160, 0.2, 4, 0, 0, 0.55,
         "camera_brightmoor_witness"},
        {"lumenar_iris", "Lumenar Iris", "Lumenar", C::BodyCamera, 1500, 220, 0.2, 5, 0, 0, 0.76, "camera_lumenar_iris"},
        {"greywell_cuffs", "Greywell Pair", "Greywell", C::Restraints, 85, 4, 0.4, 14, 0.05, 0, 0.60, "restraints_greywell"},
        {"brightmoor_beam", "Brightmoor Beam", "Brightmoor", C::Flashlight, 170, 18, 0.5, 6, 0, 0, 0.60,
         "flashlight_brightmoor_beam"},
        {"caldera_field", "Caldera Field Kit", "Caldera Medical", C::MedicalKit, 720, 240, 1.8, 4, 0.10, 0, 0.60,
         "medkit_caldera_field"},
        {"caldera_responder", "Caldera Responder", "Caldera Medical", C::MedicalKit, 1650, 380, 2.2, 5, 0.20, 0, 0.82,
         "medkit_caldera_responder"},
        {"brightmoor_scout", "Brightmoor Scout", "Brightmoor", C::Binoculars, 980, 30, 0.9, 11, 0, 0, 0.60,
         "binoculars_brightmoor_scout"},
        {"caldera_ropeworks", "Caldera Ropeworks Set", "Caldera Medical", C::RescueSet, 4300, 380, 6.0, 7, 0.25, 0, 0.66,
         "rescue_caldera_ropeworks"},
        {"hexley_burrow", "Hexley Burrow", "Hexley Dynamics", C::HazardRobot, 148000, 11500, 48, 9, 0.60, 2, 0.74,
         "robot_hexley_burrow"},
        {"brightmoor_relay", "Brightmoor Relay", "Brightmoor", C::CommsSet, 7600, 620, 4.0, 7, 0.20, 0, 0.60,
         "comms_brightmoor_relay"},
        {"lumenar_mast", "Lumenar Mast", "Lumenar", C::CommsSet, 12400, 760, 3.6, 9, 0.25, 0, 0.80, "comms_lumenar_mast"},
    };
}

std::vector<ItemModel> specialistModels() {
    using C = Category;
    return {
        {"tarnfield_marshal", "Tarnfield Marshal", "Tarnfield Arms", C::Sidearm, 1100, 90, 1.1, 12, 0.15, 1, 0.50,
         "sidearm_tarnfield_marshal"},
        {"hexley_vesper", "Hexley Vesper", "Hexley Dynamics", C::Sidearm, 3100, 210, 0.7, 9, 0.20, 2, 0.80,
         "sidearm_hexley_vesper"},
        {"aldane_ranger", "Aldane Ranger", "Aldane Works", C::PatrolRifle, 3600, 270, 3.4, 11, 0.35, 1, 0.55,
         "rifle_aldane_ranger"},
        {"corvane_c3", "Corvane C3", "Corvane", C::Carbine, 7200, 460, 2.2, 9, 0.50, 2, 0.74, "carbine_corvane_c3"},
        {"hexley_meridian", "Hexley Meridian", "Hexley Dynamics", C::PrecisionRifle, 17600, 860, 5.2, 11, 0.75, 2, 0.90,
         "precision_hexley_meridian"},
        {"corvane_gate", "Corvane Gate", "Corvane", C::Shotgun, 4400, 260, 3.0, 11, 0.35, 1, 0.72, "shotgun_corvane_gate"},
        {"fenwick_lob", "Fenwick Lob", "Fenwick Safety", C::LessLethalLauncher, 2900, 340, 2.4, 7, 0.35, 1, 0.58,
         "launcher_fenwick_lob"},
        {"lumenar_hush", "Lumenar Hush", "Lumenar", C::LessLethalLauncher, 5200, 420, 2.0, 8, 0.40, 1, 0.77,
         "launcher_lumenar_hush"},
        {"hexley_screen", "Hexley Folding Screen", "Hexley Dynamics", C::Shield, 6400, 240, 7.5, 7, 0.30, 2, 0.88,
         "shield_hexley_screen"},
        {"hexley_sable", "Hexley Sable", "Hexley Dynamics", C::Helmet, 3400, 150, 1.3, 8, 0.10, 2, 0.88, "helmet_hexley_sable"},
        {"greywell_carrier", "Greywell Pocket Carrier", "Greywell", C::BodyArmour, 4600, 230, 3.4, 6, 0, 0, 0.76,
         "armour_greywell_carrier"},
        {"brightmoor_kestrel", "Brightmoor Kestrel", "Brightmoor", C::ObservationDrone, 14500, 1900, 1.6, 4, 0.35, 0, 0.62,
         "drone_brightmoor_kestrel"},
        {"hexley_lark", "Hexley Lark", "Hexley Dynamics", C::ObservationDrone, 27500, 2600, 1.1, 5, 0.40, 2, 0.85,
         "drone_hexley_lark"},
        {"hexley_marten", "Hexley Marten", "Hexley Dynamics", C::InspectionRobot, 19800, 1700, 3.2, 6, 0.35, 0, 0.74,
         "robot_hexley_marten"},
        {"lumenar_quill", "Lumenar Quill", "Lumenar", C::Headset, 620, 80, 0.3, 5, 0, 0, 0.70, "headset_lumenar_quill"},
        {"caldera_surge", "Caldera Surge Pack", "Caldera Medical", C::TraumaKit, 2400, 520, 3.0, 5, 0.30, 0, 0.84,
         "trauma_caldera_surge"},
        {"lumenar_owl", "Lumenar Owl", "Lumenar", C::HelmetOptic, 5800, 410, 0.6, 6, 0.25, 2, 0.78, "optic_lumenar_owl"},
    };
}

std::vector<Supplier> defaultSuppliers() {
    // name, price factor, reliability, lead time in days
    return {{"Marrow Street Supply", 0.90, 0.72, 55},
            {"Civic Outfitters Cooperative", 1.00, 0.88, 40},
            {"Northquay Procurement", 1.08, 0.95, 32},
            {"Pell & Harrow Direct", 0.96, 0.82, 26},
            {"Statehouse Framework Store", 1.16, 0.985, 48}};
}

} // namespace metro::est
