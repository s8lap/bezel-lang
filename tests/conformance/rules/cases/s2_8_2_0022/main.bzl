//! case: s2_8_2_0022
//! doc: spec
//! section: 2.8.2
//! title: an imported interface's generic method called at a uint type
//!   argument returns the uint it was given
//! rule: **Instantiate** every public generic type and generic method at
//!   arbitrary module-external type arguments satisfying the declared
//!   constraints. ... An external instantiation behaves identically to a
//!   same-module instantiation of the same generic at the same arguments.
//! cites: 2.8.2
//! expect: run
//! stdout: 7
//! notes: Harvested from rev-m15 (app_disp_uint): the uint instantiation of
//!   a dispatched generic method stays admitted by the #10568 refusal.
//!   Multi-module.
module ADispUint;
import LDU;

public class PDispUint
  public static method Main(): int
    var id: IMapU := new IdentU();
    var r := id.MapU<uint>(7);
    Console.WriteLine(r);
    return 0;
  end Main;
end PDispUint;
