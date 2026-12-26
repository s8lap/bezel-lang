//! case: s7_1_9732
//! doc: spec
//! section: 7.1
//! title: a user subclass of TextReader converts to TextReader? and passes through a parameter as non-null
//! rule: A non-nullable reference type implicitly converts to its nullable form.
//! cites: 7.1
//! expect: run
//! stdout: 300
//! issue: 9857
//! notes: Harvested from the #9797 review (r43-rev-c232-9797, probe p09_subclass_loop; green on the
//!   base too, so a control for the TextReader? carrier). The subclass overrides both abstract
//!   members of TextReader (stdlib 7.4). Use returns 1 for a non-null reader, -1 for null.
module Conf;
import System.IO;

public class MyReader : TextReader
  public override method Read(): int
    return 42;
  end Read;

  public override method ReadLine(): string?
    return null;
  end ReadLine;
end MyReader;

public class Program
  static method Use(r: TextReader?): int
    if r = null then return -1; end;
    return 1;
  end Use;

  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 300 do
      using var m := new MyReader();
      var t: TextReader? := m;
      total += Use(t);
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
