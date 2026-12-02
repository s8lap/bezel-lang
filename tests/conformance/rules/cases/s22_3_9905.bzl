//! case: s22_3_9905
//! doc: spec
//! section: 22.3
//! title: the contextual `scoped` modifier before a name is admitted on a function-typed method parameter
//! rule: On a *function-typed* parameter: the callee may store the callback
//! cites: 22.3, 28.14
//! expect: accept
//! issue: 10133
//! notes: Harvested from rev-m90 (#10133) (h14). 
module Conf;
// trace: §22.3: scoped on a function-typed parameter is the storage-bounded callback modifier; one modifier then the name f is legal; the (int) -> int parameter type carries none of its own.

public class Program
  public method F(scoped f: (int) -> int)
  end F;
end Program;
