//! case: s21_4_9926
//! doc: spec
//! section: 21.4
//! title: an Object-annotated for variable over a generic source boxes the IEnumerable element type
//! rule: any type to `Object`: reference types (classes including the heap arrays, interfaces,
//!   `string`, function types) directly; value types (primitives, records, enums, choices,
//!   non-owning inline arrays, the unit type) by boxing
//! cites: 21.4, 5.1, 8.6
//! expect: run
//! output: True
//!   False
//!   4000000001
//! issue: 9987
//! notes: SrcU<int> implements IEnumerable<uint>: the element type is the IEnumerable argument
//!   uint, not the class's first type argument int (14.1). The box holds a uint: x is uint is true,
//!   x is int is false.
module Conf;
// trace: SrcU<K>: IEnumerable<uint> yields uint elements whatever K is; here one element 4000000001u
// trace: boxed at the Object annotation: x is uint True, x is int False, payload 4000000001

public class EnU: IEnumerator<uint>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 1;
  end MoveNext;
  public property Current: uint => 4000000001u;
end EnU;

public class SrcU<K>: IEnumerable<uint>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<uint>
    return new EnU();
  end GetEnumerator;
end SrcU;

public class Program
  public static method Main()
    using var a := new SrcU<int>();
    for var x: Object in a do
      Console.WriteLine(x is uint);
      Console.WriteLine(x is int);
      Console.WriteLine(x);
    end;
  end Main;
end Program;
