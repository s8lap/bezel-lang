//! case: s8_6_0022
//! doc: spec
//! section: 8.6
//! title: an enum value passed at an Object formal is boxed and renders the
//!   enum's qualified name
//! rule: When a value type is used where `Object` (or an interface
//!   implemented by the value type) is expected, the value is **boxed**: a
//!   heap-allocated wrapper holds the value. ... For body records that do
//!   not satisfy auto-equality conditions, and for enums: the type's
//!   qualified name
//! cites: 8.6, 8.5
//! expect: run
//! stdout: App.Color
//! notes: Harvested from rev-m39 (p_enum_local). Same-module twin of the
//!   cross-module shape the rejected #10661 touched.
module App;

public enum Color
  Red, Green;
end Color;

public class M
  public static method F(x: Object): string
    return x.ToString();
  end F;
end M;

public class Program
  public static method Main(): int
    Console.WriteLine(M.F(Color.Red));
    return 0;
  end Main;
end Program;
