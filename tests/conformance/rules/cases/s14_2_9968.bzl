//! case: s14_2_9968
//! doc: spec
//! section: 14.2
//! title: a generic body reaches an inherited interface member through a derived-interface bound
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which conformance category T belongs to
//! cites: 14.2
//! expect: run
//! stdout: o5
//! issue: 10103
//! notes: Harvested from the #10103 review (rev-m78).
module Conf;
// trace: T: IDer, and IDer extends IBase, so T's surface holds Other and the inherited Val. Other() = "o"; Val() = 5 whose ToString is "5". The line is o5.

public interface IBase
  method Val(): int;
end IBase;

public interface IDer: IBase
  method Other(): string;
end IDer;

public class Impl: IDer
  public method Val(): int
    return 5;
  end Val;
  public method Other(): string
    return "o";
  end Other;
end Impl;

public class Prog
  public static method F<T>(e: T): string where T: IDer
    return e.Other() + e.Val().ToString();
  end F;

  public static method Main()
    using var a := new Impl();
    Console.WriteLine(F<Impl>(a));
  end Main;
end Prog;
