#include "Topuria.h"
#include "McGregor.h"
#include "Poirier.h"
#include "Volkanovski.h"
#include "Holloway.h"
#include "Gaethje.h"
#include "Oliveira.h"
#include "Makhachev.h"
#include "FighterFactory.h"
#include <stdexcept>

const std::vector<FighterProfile>& FighterFactory::roster() {
    static const std::vector<FighterProfile> profiles{
        Topuria::makeProfile(),
        McGregor::makeProfile(),
        Poirier::makeProfile(),
        Volkanovski::makeProfile(),
        Holloway::makeProfile(),
        Gaethje::makeProfile(),
        Oliveira::makeProfile(),
        Makhachev::makeProfile()
    };
    return profiles;
}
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
    default: throw std::out_of_range("Unknown fighter roster index");
    }
}
std::unique_ptr<Fighter> FighterFactory::create(const std::string& id) {
    const auto& profiles = roster();
    for (int i = 0; i < count(); ++i)
        if (profiles[static_cast<std::size_t>(i)].id == id) return create(i);
    throw std::invalid_argument("Unknown fighter id: " + id);
}
