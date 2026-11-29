//! case: s28_14_9501
//! doc: spec
//! section: 28.14
//! title: a type-qualified property reference is a verified argument form at a scoped function-typed parameter
//! rule: The verified forms are lambda literals and method references (whose capture is the receiver)
//! cites: 28.14, 27.6, 27.7.1
//! expect: run
//! output: 3
//!   2
//!   5
//! notes: Harvested from the #9888 review (r43-rev-c300-9884, probe s_heap; loop removed, plain, generic and
//!   second-argument shapes kept). A property reference is a method reference (27.6), so it is a verified
//!   form. Trace: Name over Box("abc") has Length 3; over Box("zz") Length 2; Bag<string>.Item over
//!   "hello" Length 5.
module Conf;

public class Box
  public property Name: string;
  public constructor(n: string)
    Name := n;
  end constructor;
end Box;

public class Bag<T>
  public property Item: T;
  public constructor(it: T)
    Item := it;
  end constructor;
end Bag;

public class Keeper
  public method Use(scoped f: (Box) -> string, b: Box): int
    return f(b).Length;
  end Use;
  public method UseG(scoped f: (Bag<string>) -> string, g: Bag<string>): int
    return f(g).Length;
  end UseG;
end Keeper;

public class Program
  public static method Main()
    var k := new Keeper();
    var b := new Box("abc");
    Console.WriteLine(k.Use(Box.Name, b));
    Console.WriteLine(k.Use(Box.Name, new Box("zz")));
    Console.WriteLine(k.UseG(Bag<string>.Item, new Bag<string>("hello")));
  end Main;
end Program;
