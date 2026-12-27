#include "test_logic.hpp"

#include "falcon/game/selector.hpp"
#include "falcon/game/snbt.hpp"

using namespace falcon;

// SNBT: what commands take, and print back.
static void testSnbt() {
    const auto tag = parseSnbt("{Health:20.0f, Tags:['a', b], Pos:[1.5d,2.0d], Count:3b, nested:{}}");
    LCHECK(tag.has_value());
    if (tag) LCHECK(toSnbt(*tag) == "{Health: 20.0f, Tags: [\"a\", \"b\"], Pos: [1.5d, 2.0d], Count: 3b, nested: {}}");
    LCHECK(!parseSnbt("{a:{}").has_value());
    LCHECK(!parseSnbt("[1,2").has_value());
}

// Target selectors: the options EntitySelectorOptions reads.
void testSelectors() {
    testSnbt();
    const Selector sel = parseSelector("@e[type=!pig,tag=a,tag=!b,distance=..5,limit=2]");
    LCHECK(!sel.failed());
    LCHECK(sel.kind == 'e');
    LCHECK(sel.options.size() == 5);
    std::set<std::string> tags{"a"};
    SelectorSubject who;
    who.type = "cow";
    who.x = 3.0;
    who.tags = &tags;
    LCHECK(selectorMatches(sel, who, {}));
    who.x = 6.0;
    LCHECK(!selectorMatches(sel, who, {}));
    who.x = 3.0;
    tags.insert("b");
    LCHECK(!selectorMatches(sel, who, {}));
    LCHECK(parseSelector("@e[nothing=1]").errorKey == "argument.entity.options.unknown");
    LCHECK(parseSelector("@e[limit=0]").failed());
    // A rotation range that goes round the back.
    who.yaw = -175.0f;
    LCHECK(selectorMatches(parseSelector("@e[y_rotation=170..-170]"), who, {}));
    who.yaw = 0.0f;
    LCHECK(!selectorMatches(parseSelector("@e[y_rotation=170..-170]"), who, {}));
}
