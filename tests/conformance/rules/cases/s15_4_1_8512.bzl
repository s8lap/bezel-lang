//! case: s15_4_1_8512
//! doc: spec
//! section: 15.4.1
//! title: a collection literal at a generic user target instantiated at double carries each double element
//! rule: Each `ei` is type-checked against `U`, must be implicitly convertible to it
//! cites: 15.4.1, 14.1
//! expect: run
//! output: 1.5
//!   2.5
//! notes: Harvested from rev-m46 (#10780): an eight-byte element type, which is wider than the 32-bit slot
//!   the generic path assumed.
module Conf;

public class Bag<T>: ICollectionLiteralTarget<Bag<T>, T>
  private owned _items: Array<T>;

  public constructor(capacity: int)
    _items := new Array<T>(capacity);
  end constructor;

  public method Push(item: T) => _items.Add(item);

  public method At(i: int): T => _items[i];

  public static method FromCollectionLiteral(elements: ReadOnlyArraySpan<T>): owned Bag<T>
    var b := new Bag<T>(elements.Length);
    for var i in 0..<elements.Length do
      b.Push(elements[i]);
    end;
    return b;
  end FromCollectionLiteral;
end Bag;

public class Program
  public static method Main(): int
    using var b: Bag<double> := [1.5, 2.5];
    Console.WriteLine(b.At(0).ToString());
    Console.WriteLine(b.At(1).ToString());
    return 0;
  end Main;
end Program;
