//! case: s15_4_1_8513
//! doc: spec
//! section: 15.4.1
//! title: int literals at a two-parameter generic user target whose element type is double convert to
//!   double
//! rule: Each `ei` is type-checked against `U`, must be implicitly convertible to it
//! cites: 15.4.1, 5.1, 14.1
//! expect: run
//! output: 3
//!   4
//! notes: Harvested from rev-m46 (#10780): the conformance names the first type parameter as the element
//!   type; int literals convert to double by 5.1 widening.
module Conf;

public class Duo<T, U>: ICollectionLiteralTarget<Duo<T, U>, T>
  private owned _items: Array<T>;

  public constructor(capacity: int)
    _items := new Array<T>(capacity);
  end constructor;

  public method Push(item: T) => _items.Add(item);

  public method At(i: int): T => _items[i];

  public static method FromCollectionLiteral(elements: ReadOnlyArraySpan<T>): owned Duo<T, U>
    var b := new Duo<T, U>(elements.Length);
    for var i in 0..<elements.Length do
      b.Push(elements[i]);
    end;
    return b;
  end FromCollectionLiteral;
end Duo;

public class Program
  public static method Main(): int
    using var b: Duo<double, string> := [3, 4];
    Console.WriteLine(b.At(0).ToString());
    Console.WriteLine(b.At(1).ToString());
    return 0;
  end Main;
end Program;
