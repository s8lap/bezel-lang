//! case: s22_3_9900
//! doc: spec
//! section: 22.3
//! title: a function-type parameter admits the `out owned` compound
//! rule: The combination `out owned` is the only modifier compound
//! cites: 22.3, 28.14
//! expect: accept
//! issue: 10132
//! notes: Harvested from rev-m90 (#10132) (h14). 
module Conf;
// trace: §22.3 names `out owned` as the one modifier compound and A.5's FuncParamMods (same set as the method ParamModifiers) admits it in a function type; Widget is an ordinary class.

public class Widget
end Widget;

public class C
  public method F(f: (out owned Widget) -> int): int
    return 0;
  end F;
end C;
