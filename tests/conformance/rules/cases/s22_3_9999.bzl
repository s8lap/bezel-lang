//! case: s22_3_9999
//! doc: spec
//! section: 22.3
//! title: the out owned modifier compound followed by a name is a legal method parameter
//! rule: The combination `out owned` is the only modifier compound
//! cites: 22.3, 28.1
//! expect: accept
//! issue: 9994
//! notes: Harvested from the rev-m49 (#9994) review (producer's cand_s22_3_out_owned_compound_param,
//!   reviewed in rev-m49; written fresh from 22.3 and A.4 Param)
module Conf;
// trace: `out owned h: Holder` is the compound modifier, then the name h, then the type: a legal parameter. The body assigns the out parameter before it returns.

public class Holder
end Holder;

public class Program
  public method F(out owned h: Holder)
    h := new Holder();
  end F;
end Program;
