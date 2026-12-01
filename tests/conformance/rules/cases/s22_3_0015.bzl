//! case: s22_3_0015
//! doc: spec
//! section: 22.3
//! title: the out owned modifier compound followed by a name is a legal lambda parameter
//! rule: The combination `out owned` is the only modifier compound
//! cites: 22.3, 28.1
//! expect: accept
//! issue: 9994
//! notes: Harvested from the rev-m49 (#9994) review (producer's cand_s22_3_out_owned_compound_lambda,
//!   reviewed in rev-m49; written fresh from 22.3 and A.7 LambdaParam)
module Conf;
// trace: `out owned h: Holder` as a lambda parameter is the compound, the name h and its type, per A.7's LambdaParam: legal. The block body assigns h.

public class Holder
end Holder;

public class Program
  public method F(): int
    var g := lambda(out owned h: Holder) => do
      h := new Holder();
    end;
    return 1;
  end F;
end Program;
