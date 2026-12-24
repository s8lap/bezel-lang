//! case: s29_1_9940
//! doc: spec
//! section: 29.1
//! title: a leaf's overriding Current is what a for loop reads over generic abstract ancestors
//! rule: `Current` returns the element at the current position.
//! cites: 29.1, 12.1
//! expect: run
//! stdout: wx1,wx2,wx1,wx2,wx1,
//! issue: 10076
//! notes: Harvested from the rev-c33 (#10076) review (probe s14_class_element_generic_ancestor_current; control, green on base and with the fix)
module Conf;
// trace: each GetEnumerator builds a Leaf. MoveNext: _i 1 -> _b = Box(wx1), true; _i 2 -> Box(wx2), true; _i 3 -> false. The loop reads Leaf.Current (an override, 12.1) = _b, so one outer pass appends 'wx1,wx2,' (8 chars). Three passes give 24 chars; the first 20 are wx1,wx2,wx1,wx2,wx1,
public class Box
  public Name: string;
  public constructor(v: string)
    Name := v;
  end constructor;
end Box;
public abstract class AbsG<T>: IEnumerator<T>
  protected _s: string;
  protected _i: int := 0;
  protected owned _b: Box := new Box("init");
  public constructor(s: string)
    _s := s;
  end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    _b := new Box(_s + _i.ToString());
    return _i <= 2;
  end MoveNext;
  public abstract readonly property Current: T;
end AbsG;
public class Leaf: AbsG<Box>
  public constructor(s: string)
    base(s);
  end constructor;
  public override property Current: Box => _b;
end Leaf;
public class Src: IEnumerable<Box>
  public virtual method GetEnumerator(): owned IEnumerator<Box>
    return new Leaf("w" + "x");
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<3 do
      var d := new Src();
      for var x in d do
        line := line + x.Name + ",";
      end for;
    end for;
    Console.WriteLine(line.Substring(0, 20));
  end Main;
end Program;
