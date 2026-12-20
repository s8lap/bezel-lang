//! case: s11_2_6106
//! doc: spec
//! section: 11.2
//! title: members inherited from a base class discharge a listed IList<int>'s obligations
//! rule: A class implements an interface implicitly: by declaring matching public members
//! cites: 11.2, 14.2; stdlib 4.1
//! expect: run
//! stdout: ok
//! notes: Harvested from rev-m65 (#10639): the obligation is met through inheritance.
module Conf;

public class Base
  public pure property Count: int => 0;
  public property IsReadOnly: bool => false;
  public property [i: int]: int
    get => 0;
    set => do end;
  end;
  public method Add(item: int) end Add;
  public method Clear() end Clear;
  public method Contains(item: int): bool return false; end Contains;
  public method Remove(item: int): bool return false; end Remove;
  public method Insert(index: int, item: int) end Insert;
  public method GetEnumerator(): owned IEnumerator<int>
    return new Array<int>(0).GetEnumerator();
  end GetEnumerator;
end Base;

public class MyL: Base, IList<int>
end MyL;

public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
