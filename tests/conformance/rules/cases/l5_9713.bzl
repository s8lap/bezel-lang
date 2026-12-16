//! case: l5_9713
//! doc: stdlib
//! section: 5
//! title: ToDictionary over a Select-sourced sequence raises ArgumentException on a
//!   repeated minted key
//! rule: `ToDictionary` (both overloads) raises `ArgumentException` when two
//!   elements yield the same key
//! cites: 5
//! expect: run
//! output: duplicate
//! issue: 10127
//! notes: Harvested from the r47 rev-m16 review (#10127, probe m15 (Select-sourced
//!   one-selector shape)). The leak half of #10127 is not stdout-observable and
//!   is pinned by the gtest rows; this case pins the stdlib 5 key contract the
//!   same code path implements.
module Conf;
// trace: Select mints k1, k2, k1; the identity key selector yields k1 twice, so ToDictionary raises ArgumentException; duplicate prints.
public class Program
  public static method Main()
    using var ns: Array<int> := [1, 2, 1];
    try
      using var d := ns.Select(lambda(x) => "k" + x.ToString()).ToDictionary(lambda(s) => s);
      Console.WriteLine("built");
    catch
      ArgumentException => Console.WriteLine("duplicate");
    end try;
  end Main;
end Program;
