//! case: s22_10_7158
//! doc: spec
//! section: 22.10
//! title: a primary-constructor parameter used only in the base call reaches the base argument
//! rule: Parameters used only in field initializers or in the inheritance clause's base
//!   call are not captured: their values flow directly into the field they
//!   initialize or the base argument they supply, and no separate parameter-named
//!   field exists
//! cites: 22.10, 27.6, 37.6
//! expect: run
//! stdout: W
//! issue: 3524
//! notes: Harvested from the #3524 review's corpus-candidates (zH_cl_ref).
//!   The primary-constructor parameter is used only in the inheritance
//!   clause's base call, so the rule says it is not captured as a field: its
//!   value flows directly into the base argument it supplies. The argument
//!   is a method reference over that parameter, and the base's constructor
//!   calls it, so the base holds the uppercased string the caller's
//!   parameter named.
module Conf;
import System;
import System.Collections.Generic;

public class B<T>
  public r: string;
  public constructor(f: () -> string)
    r := f();
  end constructor;
end B;

public class G<T>(s: string): B<T>(s.ToUpper) end G;

public class Program
  public static method Main(): int
    using var g := new G<long>("w");
    Console.WriteLine(g.r);
    return 0;
  end Main;
end Program;
