//! case: s12_5_8902
//! doc: spec
//! section: 12.5
//! title: an abstract class listing IList<int> need not declare the members it leaves abstract
//! rule: An abstract class need not override every abstract member of its base.
//! cites: 12.5, 11.2
//! expect: run
//! stdout: ok
//! notes: Harvested from rev-m65 (#10639): the abstract class is not charged the head's obligation.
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
