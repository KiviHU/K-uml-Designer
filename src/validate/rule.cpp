#include "validate/rule.h"

namespace kuml {

RuleRegistry RuleRegistry::createDefault() {
    RuleRegistry registry;
    registerCommonRules(registry);
    registerClassRules(registry);
    registerUseCaseRules(registry);
    registerStateRules(registry);
    registerActivityRules(registry);
    registerSequenceRules(registry);
    return registry;
}

} // namespace kuml
