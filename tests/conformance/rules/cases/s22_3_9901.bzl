//! case: s22_3_9901
//! doc: spec
//! section: 22.3
//! title: a function-type parameter admits a single `scoped` modifier before its name
//! rule: `scoped` — storage-bounded retention
//! cites: 22.3, 28.14
//! expect: accept
//! issue: 10132
//! notes: Harvested from rev-m90 (#10132) (h14). 
module Conf;
// trace: A.5: FuncParamType ::= FuncParamMods? (Identifier ":")? Type with FuncParamMods admitting scoped; scoped is contextual (B.2) and is the modifier when a name follows. One modifier, one name: legal; the fix for the ill-ordered modifier pair must not touch it.

public class Widget
end Widget;

public class C
  public method F(f: (scoped x: Widget) -> int): int
    return 0;
  end F;
end C;
