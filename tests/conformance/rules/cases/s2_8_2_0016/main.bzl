//! case: s2_8_2_0016
//! doc: spec
//! section: 2.8.2
//! title: an imported interface's generic method called at long with an int
//!   literal returns that value
//! rule: **Instantiate** every public generic type and generic method at
//!   arbitrary module-external type arguments satisfying the declared
//!   constraints. ... An external instantiation behaves identically to a
//!   same-module instantiation of the same generic at the same arguments.
//! cites: 2.8.2
//! expect: run
//! stdout: 5
//! notes: Harvested from r47-m15-xmod-generic-refusal
//!   (disp_long_int_literal), the admitting twin of the #10568 refusal.
//!   Multi-module.
module Appe;
import Libe;

public class AppPe
  public static method Main(): int
    var id: IMape := new Idente();
    var r := id.Mape<long>(5);
    Console.WriteLine(r);
    return 0;
  end Main;
end AppPe;
