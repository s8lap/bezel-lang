//! case: s12_5_8902
//! doc: spec
//! section: 12.5
//! title: an abstract class listing IList<int> that leaves out its members is rejected
//! rule: It has every member of an interface that it lists, at least as an `abstract` declaration
//! cites: 12.5, 11.2
//! expect: reject
//! diagnostic: does not implement
//! issue: 11330
//! notes: Harvested from rev-m65 (#10639) with the opposite verdict; v0.377 decided the question (#11330): an abstract class that lists an interface declares the members it leaves open.
module Conf;

public abstract class MyL: IList<int>
  public method GetEnumerator(): owned IEnumerator<int>
    return new Array<int>(0).GetEnumerator();
  end GetEnumerator;
end MyL;

public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
