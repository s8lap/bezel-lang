//! case: s28_8_9692
//! doc: spec
//! section: 28.8
//! title: a TextReader if-expression over two borrows passed to an owned parameter is rejected
//! rule: When a parameter is `owned`, the caller relinquishes ownership and may not use the argument after the call
//! cites: 28.8, 28.3, 20
//! expect: reject
//! diagnostic: borrow cannot be passed
//! issue: 9399
//! notes: Harvested from the #9399 review (r43-rev-c234-9399, probe rej_tr_shapes, the if-of-borrows shape
//!   alone). Both arms are borrows of H's field, and 20's arm-meet makes the if expression a borrow, so
//!   it cannot be passed at an owned parameter.
module Conf;
import System.IO;

public class R: TextReader
  public override method Read(): int
    return -1;
  end Read;

  public override method ReadLine(): string?
    return "r";
  end ReadLine;
end R;

public class H
  public owned f: TextReader;

  public constructor()
    f := new R();
  end constructor;

  public property P: TextReader => f;

  public method G(): TextReader => f;
end H;

public class Program
  public static method Take(owned r: TextReader): int
    return 1;
  end Take;

  public static method Main()
    using var h := new H();
    var c := true;
    Console.WriteLine(Take((if c then h.f else h.P)));
  end Main;
end Program;
