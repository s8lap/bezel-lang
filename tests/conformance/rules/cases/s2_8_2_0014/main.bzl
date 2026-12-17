//! case: s2_8_2_0014
//! doc: spec
//! section: 2.8.2
//! title: an imported interface method without type parameters is called
//!   through the interface
//! rule: **Type-check** every well-formed use of the module's public
//!   surface
//! cites: 2.8.2
//! expect: run
//! stdout: abc
//! notes: Harvested from r47-m15-xmod-generic-refusal
//!   (disp_plain_iface_method), the control of the #10568 refusal: a method
//!   with no type parameters of its own is not generic. Multi-module.
module Appc;
import Libc;

public class AppPc
  public static method Main(): int
    var id: IPlainc := new PIdentc();
    var r := id.Takec("abc");
    Console.WriteLine(r);
    return 0;
  end Main;
end AppPc;
