//! case: s2_8_2_0015
//! doc: spec
//! section: 2.8.2
//! title: an imported interface's generic method called at a char type
//!   argument returns the char it was given
//! rule: **Instantiate** every public generic type and generic method at
//!   arbitrary module-external type arguments satisfying the declared
//!   constraints. ... An external instantiation behaves identically to a
//!   same-module instantiation of the same generic at the same arguments.
//! cites: 2.8.2
//! expect: run
//! stdout: True
//! notes: Harvested from r47-m15-xmod-generic-refusal (disp_char_type_arg),
//!   the admitting twin of the #10568 refusal. The corpus compares the char
//!   instead of printing it. Multi-module.
module Appd;
import Libd;

public class AppPd
  public static method Main(): int
    var id: IMapd := new Identd();
    var r := id.Mapd<char>('a');
    Console.WriteLine(r = 'a');
    return 0;
  end Main;
end AppPd;
