//! case: s28_11_9926
//! doc: spec
//! section: 28.11
//! title: Array and inline array literals of a string field read in a method leave the field readable
//! rule: stores the reference
//! cites: 28.11, 28.9, 15.4
//! expect: run
//! stdout: 5960
//! notes: Harvested from the #9361 review (r43-rev-m204-9361-ff1). Probe a07 (the unused assigning method
//!   dropped). Arr returns 3 x len and the field read adds len: 4 x 1490 = 5960. s is "hello" followed by
//!   i, so its length is 6 for i < 10, 7 for i < 100 and 8 for i < 200; over the 200 passes the lengths
//!   sum to 1490.
module Conf;

public class H
  public name: string;

  public constructor(n: string)
    name := n;
  end constructor;

  public method Arr(): int
    var a: Array<string> := [name, name];
    var b: [1]string := [name];
    return a[0].Length + a[1].Length + b[0].Length;
  end Arr;
end H;

public class Program
  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      var s := "he" + "llo" + i.ToString();
      var h := new H(s);
      total := total + h.Arr() + h.name.Length;
      i := i + 1;
    end while;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
