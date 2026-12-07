#include "TheoryModule.h"

namespace theory {
const std::vector<const Module*>& modules() {
    static const std::vector<const Module*> all{&westernModule(), &microtonalModule()};
    return all;
}
const Module* findModule(std::string_view id) {
    for (const auto* module : modules())
        if (module->id() == id)
            return module;
    return nullptr;
}
const Module& moduleFor(const pitch::Tuning& tuning, double baseHz) {
    if (microtonalModule().owns(tuning, baseHz))
        return microtonalModule();
    return westernModule();
}
} // namespace theory
