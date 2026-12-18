//! case: s2_8_3_7456
//! doc: spec
//! section: 2.8.3
//! title: a non-generic class's static initializer runs once before its async static method body
//! rule: exactly one copy of its static state and one recorded initialization
//! cites: 2.8.3, 22.12, 22.13
//! expect: run
//! output: init
//!   boom
//!   9
//!   done
//! notes: Harvested from rev-m47 (#10743): the non-generic control of the generic async static shape.
module Conf;

class Helper
  public static method Next(): int
    Console.WriteLine("init");
    return 9;
  end Next;
end Helper;

class G
  private static readonly _n: int := Helper.Next();

  public static async method Run(): Task<int>
    Console.WriteLine("boom");
    Console.WriteLine(_n);
    return _n;
  end Run;
end G;

class Program
  public static async method Main(): Task<int>
    _ := await G.Run();
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
