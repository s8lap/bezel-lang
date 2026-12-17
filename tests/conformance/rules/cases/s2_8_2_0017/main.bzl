//! case: s2_8_2_0017
//! doc: spec
//! section: 2.8.2
//! title: an imported interface's generic method called at a bool type
//!   argument returns the bool it was given
//! rule: **Instantiate** every public generic type and generic method at
//!   arbitrary module-external type arguments satisfying the declared
//!   constraints. ... An external instantiation behaves identically to a
//!   same-module instantiation of the same generic at the same arguments.
//! cites: 2.8.2
//! expect: run
//! stdout: True
//! notes: Harvested from r47-m15-xmod-generic-refusal (disp_bool_type_arg),
//!   the twin of the first #10568 cut that refused bool. Multi-module.
module Appf;
import Libf;

public class AppPf
  public static method Main(): int
    var id: IMapf := new Identf();
    var r := id.Mapf<bool>(true);
    Console.WriteLine(r);
    return 0;
  end Main;
end AppPf;
