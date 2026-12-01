//! case: s14_1_9319
//! doc: spec
//! section: 14.1
//! title: writes to a field inherited from a closed generic base land at the base's instantiation
//! rule: An **instantiation** of a generic declaration is the constructed type or constructed member obtained by substituting type arguments for its type parameters
//! cites: 14.1, 12.1
//! expect: run
//! output: 2tt
//!   16tt
//!   17w
//! issue: 10010
//! notes: Harvested from the #10010 review (rev-m29, probe q4_write; written fresh from 14.1). The same
//!   instantiation rule governs a WRITE as a read: C: A<string> and D<T>: A<string> inherit a_t as a
//!   string and a_i as an int, whether the write is bare, `this.`-qualified, read-modify-write, or made
//!   from a generic method of C whose own type parameter is unrelated.
module Conf;
// trace: C("x"): SetI(1), SetI2(2), SetT("tt") leave a_i = 2, a_t = "tt": "2tt". WriteC<int>: SetI(2 + 5) = 7,
// trace: IncI -> 8, IncI2 -> 9. WriteC<bool>: SetI(9 + 5) = 14, then 15, 16: "16tt". D<double>(4.5): base("dd")
// trace: leaves a_i = 10; WriteD: SetI(10 + 7) = 17, SetT("w"): "17w"

public class A<T>
  protected a_t: T;
  protected a_i: int := 10;
  public constructor(t: T)
    a_t := t;
  end constructor;
end A;

public class C: A<string>
  public constructor(t: string)
    base(t);
  end constructor;
  public method SetI(v: int)
    a_i := v;
  end SetI;
  public method SetI2(v: int)
    this.a_i := v;
  end SetI2;
  public method SetT(s: string)
    a_t := s;
  end SetT;
  public method GetI(): int => a_i;
  public method GetT(): string => a_t;
  public method IncI<T>(x: T)
    a_i := a_i + 1;
  end IncI;
  public method IncI2<T>(x: T)
    this.a_i := this.a_i + 1;
  end IncI2;
end C;

public class D<T>: A<string>
  protected d_t: T;
  public constructor(t: T)
    base("dd");
    d_t := t;
  end constructor;
  public method SetI(v: int)
    a_i := v;
  end SetI;
  public method SetT(s: string)
    a_t := s;
  end SetT;
  public method GetI(): int => a_i;
  public method GetT(): string => a_t;
end D;

public class Program
  public static method WriteC<T>(c: C, x: T)
    c.SetI(c.GetI() + 5);
    c.IncI<T>(x);
    c.IncI2<T>(x);
  end WriteC;

  public static method WriteD<T>(d: D<T>)
    d.SetI(d.GetI() + 7);
    d.SetT("w");
  end WriteD;

  public static method Main()
    using var c := new C("x");
    c.SetI(1);
    c.SetI2(2);
    c.SetT("tt");
    Console.WriteLine(c.GetI().ToString() + c.GetT());
    WriteC<int>(c, 3);
    WriteC<bool>(c, true);
    Console.WriteLine(c.GetI().ToString() + c.GetT());
    using var d := new D<double>(4.5);
    WriteD<double>(d);
    Console.WriteLine(d.GetI().ToString() + d.GetT());
  end Main;
end Program;
