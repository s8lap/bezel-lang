//! case: s29_2_9900
//! doc: spec
//! section: 29.2
//! title: a for-in over an owned IList call source that breaks on the first element
//! rule: `break` exits the surrounding `do ... end`, triggering disposal of both.
//! cites: 29.2, 28.3
//! expect: run
//! stdout: 400
//! notes: Harvested from the #9617 review (r43-rev-m257-9617, a_break). An owned `IList<string>` call
//!   is the loop's source; the loop body adds the first element's length ("ab", 2) and breaks, so 2 per
//!   iteration, 400 over 200. IList<T> extends IEnumerable<T> (stdlib 4.1), so the loop is the
//!   IEnumerable desugaring and `break` leaves the wrapper block that disposes the source.
module Conf;

public class Program
  method MkList(): owned IList<string>
    var arr: Array<string> := [];
    arr.Add("ab");
    arr.Add("cde");
    return arr;
  end MkList;

  public static method Main(): int
    var t := 0;
    var p := new Program();
    for var i in 0 ..< 200 do
      for var s in p.MkList() do
        t := t + s.Length;
        break;
      end for;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
