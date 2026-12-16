//! case: l5_9714
//! doc: stdlib
//! section: 5
//! title: ToDictionary does not raise when every element yields a distinct key
//! rule: `ToDictionary` (both overloads) raises `ArgumentException` when two
//!   elements yield the same key
//! cites: 5
//! expect: run
//! output: built
//! issue: 10127
//! notes: Harvested from the r47 rev-m16 review (#10127, probe c01/m04 (admitting
//!   twin)). The leak half of #10127 is not stdout-observable and is pinned by
//!   the gtest rows; this case pins the stdlib 5 key contract the same code
//!   path implements.
module Conf;
// trace: the keys x, y, z are distinct: no two elements yield the same key, so the only stated raise condition does not hold; built prints.
public class Program
  public static method Main()
    using var ws: Array<string> := ["x", "y", "z"];
    try
      using var d := ws.ToDictionary(lambda(s) => s);
      Console.WriteLine("built");
    catch
      ArgumentException => Console.WriteLine("duplicate");
    end try;
  end Main;
end Program;
