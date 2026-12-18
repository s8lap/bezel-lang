//! case: s2_8_3_7455
//! doc: spec
//! section: 2.8.3
//! title: one generic class at five type arguments runs its static initializer once per
//!   instantiation
//! rule: exactly one copy of its static state and one recorded initialization
//! cites: 2.8.3, 22.12, 22.13, 14.1
//! expect: run
//! output: init
//!   boom
//!   9
//!   m1
//!   init
//!   boom
//!   9
//!   m2
//!   init
//!   boom
//!   9
//!   m3
//!   init
//!   boom
//!   9
//!   m4
//!   init
//!   boom
//!   9
//!   m5
//!   done
//! notes: Harvested from rev-m47 (#10743, fix on r30-c1): G<int>, G<long>, G<double>, G<string> and G<P>
//!   are five types (rule 3), each with its own static state and one initialization (rule 4); the
//!   async static method touches the field.
module Conf;

record P
  public X: int;
end P;

class Helper
  public static method Next(): int
    Console.WriteLine("init");
    return 9;
  end Next;
end Helper;

class G<T>
  private static readonly _n: int := Helper.Next();

  public static async method Run(): Task<int>
    Console.WriteLine("boom");
    Console.WriteLine(_n);
    return _n;
  end Run;
end G;

class Program
  public static async method Main(): Task<int>
    _ := await G<int>.Run();
    Console.WriteLine("m1");
    _ := await G<long>.Run();
    Console.WriteLine("m2");
    _ := await G<double>.Run();
    Console.WriteLine("m3");
    _ := await G<string>.Run();
    Console.WriteLine("m4");
    _ := await G<P>.Run();
    Console.WriteLine("m5");
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
