//! case: s11_2_6104
//! doc: spec
//! section: 11.2
//! title: a generic class that declares the full IList<T> member set conforms
//! rule: A class implements an interface implicitly: by declaring matching public members
//! cites: 11.2, 14.1; stdlib 4.1
//! expect: run
//! stdout: ok
//! notes: Harvested from rev-m65 (#10639): the admitting twin of the missing-members rejection; the member
//!   set is judged at the declaration with T abstract.
module Conf;

public class MyL<T>: IList<T>
  public pure property Count: int => 0;
  public property IsReadOnly: bool => false;
  public property [i: int]: T
    get => default(T);
    set => do end;
  end;
  public method Add(item: T) end Add;
  public method Clear() end Clear;
  public method Contains(item: T): bool return false; end Contains;
  public method Remove(item: T): bool return false; end Remove;
  public method Insert(index: int, item: T) end Insert;
  public method GetEnumerator(): owned IEnumerator<T>
    return new Array<T>().GetEnumerator();
  end GetEnumerator;
end MyL;

public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
