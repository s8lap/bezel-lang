//! case: s16_1_0007
//! doc: spec
//! section: 16.1
//! title: a range literal at a Range<long> field, return and parameter
//!   position takes long from the position
//! rule: takes its `T` from its **position** where the position supplies an
//!   integer type or `char`: a declared `Range<T>` location (`var r:
//!   Range<long> := 0..10;`, a `Range<T>` field, parameter or return, an
//!   argument at a `Range<T>` parameter) ... The literal is read as a
//!   `Range<T>` when every written endpoint converts to `T` under
//! cites: 16.1
//! expect: run
//! output: 10
//!   6
//!   10
module Conf;

public class Holder
  private _r: Range<long> := 0..4;

  public static method Make(): Range<long>
    return 1..3;
  end Make;

  public static method Sum(r: Range<long>): long
    var s: long := 0;
    for var i in r do s := s + i; end for;
    return s;
  end Sum;

  public method FieldSum(): long
    return Sum(_r);
  end FieldSum;
end Holder;

public class Program
  public static method Main()
    var h := new Holder();
    Console.WriteLine(Holder.Sum(0..4));
    Console.WriteLine(Holder.Sum(Holder.Make()));
    Console.WriteLine(h.FieldSum());
  end Main;
end Program;
