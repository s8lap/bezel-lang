//! case: l5_9710
//! doc: stdlib
//! section: 5
//! title: the one-selector ToDictionary raises ArgumentException when two string
//!   elements yield the same key
//! rule: `ToDictionary` (both overloads) raises `ArgumentException` when two
//!   elements yield the same key
//! cites: 5
//! expect: run
//! output: duplicate
//! issue: 10127
//! notes: Harvested from the r47 rev-m16 review (#10127, probe m11 (one-selector
//!   shape)). The leak half of #10127 is not stdout-observable and is pinned by
//!   the gtest rows; this case pins the stdlib 5 key contract the same code
//!   path implements.
module Conf;
// trace: the identity key selector yields x, y, x: two elements yield the key x, so ToDictionary raises ArgumentException; the arm prints duplicate and built is never reached.
public class Program
  public static method Main()
    using var ws: Array<string> := ["x", "y", "x"];
    try
      using var d := ws.ToDictionary(lambda(s) => s);
      Console.WriteLine("built");
    catch
      ArgumentException => Console.WriteLine("duplicate");
    end try;
  end Main;
end Program;
