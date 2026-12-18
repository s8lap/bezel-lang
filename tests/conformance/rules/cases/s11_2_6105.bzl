//! case: s11_2_6105
//! doc: spec
//! section: 11.2
//! title: a class that lists IReadOnlyCollection<int> without declaring Count does not implement it
//! rule: A class implements an interface implicitly: by declaring matching public members
//! cites: 11.2, 14.2; stdlib 4.1
//! expect: reject
//! diagnostic: Count
//! notes: Harvested from rev-m65 (#10639): the single-member shape; only the head's own Count is missing.
module Conf;

public class MyL: IReadOnlyCollection<int>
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
