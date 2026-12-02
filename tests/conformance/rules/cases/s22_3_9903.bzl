//! case: s22_3_9903
//! doc: spec
//! section: 22.3
//! title: the contextual `scoped` modifier before a name is admitted on a lambda parameter
//! rule: `scoped` — storage-bounded retention
//! cites: 22.3, 27.3
//! expect: accept
//! issue: 10133
//! notes: Harvested from rev-m90 (#10133) (h14). 
module Conf;
// trace: A.7: LambdaParam ::= FuncParamMods? Identifier (":" Type)? and FuncParamMods admits scoped; one modifier then a name is legal. (The scoped-on-int semantic question is not asked of a lambda parameter by this rule.)

public class Program
  public method F(): int
    var g := lambda(scoped x: int) => 1;
    return 1;
  end F;
end Program;
