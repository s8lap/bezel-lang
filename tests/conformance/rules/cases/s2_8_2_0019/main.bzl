//! case: s2_8_2_0019
//! doc: spec
//! section: 2.8.2
//! title: an imported generic class instantiated at uint reads its indexer
//!   as the uint it was constructed with
//! rule: **Instantiate** every public generic type and generic method at
//!   arbitrary module-external type arguments satisfying the declared
//!   constraints. ... An external instantiation behaves identically to a
//!   same-module instantiation of the same generic at the same arguments.
//! cites: 2.8.2
//! expect: run
//! stdout: 7
//! notes: Harvested from r47-m15-xmod-generic-refusal (idx_uint_element),
//!   the twin of the first #10603 cut that refused uint. Multi-module.
module XAg;
import LXg;

public class AppCg
  public static method Main(): int
    using var b := new GCg<uint>(7);
    var r := b[1];
    Console.WriteLine(r);
    return 0;
  end Main;
end AppCg;
