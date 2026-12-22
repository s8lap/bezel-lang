//! case: s15_4_0034
//! doc: spec
//! section: 15.4
//! title: AddRange from an iterator with enumerator-owned yields is held at the checked-disposal backstop
//! rule: Nor is an iterator call whose yields are enumerator-owned: what it places is held under §28.11's borrowing-collection store residual and meets §28.2's backstop
//! cites: 15.4, 28.11, 28.2, 29.2
//! expect: run
//! flags: --checked-disposal
//! stdout: item disposed
//!   faulted
//! issue: 7426
module Conf;

public class Item
  public Tag: int := 7;
  public constructor()
  end constructor;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;

public class Program
  public static method Gen(): IEnumerable<Item>
    yield return new Item();
  end Gen;

  public static method Main()
    var a: Array<Item> := [];
    a.AddRange(Gen());
    try
      Console.WriteLine(a[0].Tag);
    catch
      DisposedAccessException => Console.WriteLine("faulted")
    end try;
  end Main;
end Program;
