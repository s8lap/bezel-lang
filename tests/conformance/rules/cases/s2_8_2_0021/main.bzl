//! case: s2_8_2_0021
//! doc: spec
//! section: 2.8.2
//! title: an imported generic class instantiated at int reads its indexer
//!   as the int it was constructed with
//! rule: **Instantiate** every public generic type and generic method at
//!   arbitrary module-external type arguments satisfying the declared
//!   constraints. ... An external instantiation behaves identically to a
//!   same-module instantiation of the same generic at the same arguments.
//! cites: 2.8.2
//! expect: run
//! stdout: 5
//! notes: Harvested from rev-m15 (app_elem_int): the int instantiation, the
//!   placeholder width of the #10603 refusal, stays admitted. Multi-module.
module AElem_int;
import LXE;

public class PElem_int
  public static method Main(): int
    using var b := new GA<int>(5);
    var r := b[1];
    Console.WriteLine(r);
    return 0;
  end Main;
end PElem_int;
