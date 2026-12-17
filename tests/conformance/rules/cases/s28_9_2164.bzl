//! case: s28_9_2164
//! doc: spec
//! section: 28.9
//! title: a string stored into an Array<Object> through an Object local outlives the local
//! rule: Whatever the mechanism, a runtime-managed value is not reclaimed while any live location
//!   refers to it … whatever that location's declared type. … a box stored through a plain
//!   parameter into a field or a borrowing-collection slot … lives while that field or slot is live
//!   and refers to it, a local bound from a read of such a location keeps what it read, and no read
//!   through a live location meets a reclaimed value, in either disposal mode.
//! cites: 28.11
//! expect: run
//! stdout: v199
//! issue: 9219
module Conf;

public class Program
  public static method Main()
    var b := new Array<Object>();
    for var i in 0..<200 do
      var s: Object := $"v{i}";
      b.Add(s);
    end for;
    Console.WriteLine(b[199]);
  end Main;
end Program;
