#include "Topuria.h"
#include "McGregor.h"
#include "Poirier.h"
#include "Volkanovski.h"
#include "Holloway.h"
#include "Gaethje.h"
#include "Oliveira.h"
#include "Makhachev.h"
#include "FighterFactory.h"
#include "CustomFighter.h"
#include <stdexcept>

namespace {
std::vector<FighterProfile>& profilesMutable() {
    static std::vector<FighterProfile> profiles = [] {
        std::vector<FighterProfile> p;
        p.reserve(8 + custom_fighters::kMaxCustom);       // custom fighters never reallocate the roster
        p = {Topuria::makeProfile(), McGregor::makeProfile(), Poirier::makeProfile(), Volkanovski::makeProfile(),
             Holloway::makeProfile(), Gaethje::makeProfile(), Oliveira::makeProfile(), Makhachev::makeProfile()};
        p.reserve(8 + custom_fighters::kMaxCustom);
        return p;
    }();
    return profiles;
}
}
const std::vector<FighterProfile>& FighterFactory::roster() { return profilesMutable(); }
void FighterFactory::appendProfile(const FighterProfile& profile) { profilesMutable().push_back(profile); }
int FighterFactory::count() { return static_cast<int>(roster().size()); }
std::unique_ptr<Fighter> FighterFactory::create(int index) {
    switch (index) {
    case 0: return std::make_unique<Topuria>();
    case 1: return std::make_unique<McGregor>();
    case 2: return std::make_unique<Poirier>();
    case 3: return std::make_unique<Volkanovski>();
    case 4: return std::make_unique<Holloway>();
    case 5: return std::make_unique<Gaethje>();
    case 6: return std::make_unique<Oliveira>();
    case 7: return std::make_unique<Makhachev>();
    default:
        if (const CustomFighterDef* d = custom_fighters::get(index)) return std::make_unique<CustomFighter>(*d);
        throw std::out_of_range("Unknown fighter roster index");
    }
}
std::unique_ptr<Fighter> FighterFactory::create(const std::string& id) {
    const auto& profiles = roster();
    for (int i = 0; i < count(); ++i)
        if (profiles[static_cast<std::size_t>(i)].id == id) return create(i);
    throw std::invalid_argument("Unknown fighter id: " + id);
}
