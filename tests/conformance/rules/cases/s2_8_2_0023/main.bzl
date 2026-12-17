//! case: s2_8_2_0023
//! doc: spec
//! section: 2.8.2
//! title: an imported interface's generic method called at an int type
//!   argument returns the int it was given
//! rule: **Instantiate** every public generic type and generic method at
//!   arbitrary module-external type arguments satisfying the declared
//!   constraints. ... An external instantiation behaves identically to a
//!   same-module instantiation of the same generic at the same arguments.
//! cites: 2.8.2
//! expect: run
//! stdout: 5
//! notes: Harvested from rev-m15 (rev_disp_int): the int instantiation of a
//!   dispatched generic method stays admitted by the #10568 refusal.
//!   Multi-module.
module ADispInt;
import LDI;

public class PDispInt
  public static method Main(): int
    var id: IMapI := new IdentI();
    var r := id.MapI<int>(5);
    Console.WriteLine(r);
    return 0;
  end Main;
end PDispInt;
