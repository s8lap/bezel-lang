//! case: s22_3_9902
//! doc: spec
//! section: 22.3
//! title: a parameter named `scoped` after a `scoped` parameter is admitted
//! rule: `scoped` — storage-bounded retention
//! cites: 22.3, 1.4
//! expect: accept
//! issue: 10133
//! notes: Harvested from rev-m90 (#10133) (h14). 
module Conf;
// trace: The first parameter has one modifier (scoped) and the name x; the second is named scoped, with a colon following, so it is the contextual keyword used as an identifier (B.2), not a modifier. Legal; the ill-ordered-pair rule must not read it.

public class Widget
end Widget;

public class C
  public method F(scoped x: Widget, scoped: int): int
    return 0;
  end F;
end C;
