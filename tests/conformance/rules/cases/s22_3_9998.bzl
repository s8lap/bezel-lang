//! case: s22_3_9998
//! doc: spec
//! section: 22.3
//! title: `out`, `ref`, `owned` and `out owned` before a parameter name are modifiers, not names
//! rule: `ref` — pass by reference. The caller writes `ref` at the call site.
//! cites: 22.3, 1.4, 22.4
//! expect: run
//! stdout: 3
//! notes: Harvested from the #9955 review (rev-m02m03, probe p6_ok_modifiers); the admitting twin of
//!   s1_4_0005. A modifier precedes the parameter's name (A.4 `ParamModifiers? Identifier ":"`), so
//!   `out x: int` declares an out parameter x, not a parameter named `out`. F assigns x := 1 and y := 2
//!   through the caller's a and b, so a + b = 3. G declares `out owned s` and assigns it. Box is a class with
//!   no destructor and no owned field, so the unused `owned z` draws no obligation.
module Conf;

public class Box
end Box;

public class Program
  public static method F(out x: int, ref y: int, owned z: Box)
    x := 1;
    y := 2;
  end F;
  public static method G(out owned s: Box)
    s := new Box();
  end G;
  public static method Main()
    var a: int := 0;
    var b: int := 0;
    F(out a, ref b, new Box());
    Console.WriteLine(a + b);
  end Main;
end Program;
