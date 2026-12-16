//! case: l5_9712
//! doc: stdlib
//! section: 5
//! title: ToDictionary raises ArgumentException when different elements yield an
//!   equal computed key
//! rule: `ToDictionary` (both overloads) raises `ArgumentException` when two
//!   elements yield the same key
//! cites: 5
//! expect: run
//! output: duplicate
//! issue: 10127
//! notes: Harvested from the r47 rev-m16 review (#10127, probe m07 (int-key shape)).
//!   The leak half of #10127 is not stdout-observable and is pinned by the
//!   gtest rows; this case pins the stdlib 5 key contract the same code path
//!   implements.
module Conf;
// trace: the elements aa and bb are different, but both yield the key 2 (their Length), so the same-key condition holds and ArgumentException is raised; duplicate prints.
public class Program
  public static method Main()
    using var ws: Array<string> := ["aa", "bb"];
    try
      using var d := ws.ToDictionary(lambda(s) => s.Length, lambda(s) => s.Length);
      Console.WriteLine("built");
    catch
      ArgumentException => Console.WriteLine("duplicate");
    end try;
  end Main;
end Program;
