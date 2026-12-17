//! case: s2_8_2_0020
//! doc: spec
//! section: 2.8.2
//! title: an imported generic method instantiated at Object with an int
//!   argument runs as a same-module one
//! rule: **Instantiate** every public generic type and generic method at
//!   arbitrary module-external type arguments satisfying the declared
//!   constraints. ... An external instantiation behaves identically to a
//!   same-module instantiation of the same generic at the same arguments.
//! cites: 2.8.2, 8.6, 14.1
//! expect: run
//! stdout: g
//! notes: Harvested from rev-m39 (p_generic_T_Object), unchanged by the
//!   rejected #10661 fix. Multi-module.
module App;
import XL;

public class Program
  public static method Main(): int
    Console.WriteLine(M.G<Object>(5));
    return 0;
  end Main;
end Program;
