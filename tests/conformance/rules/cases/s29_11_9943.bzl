//! case: s29_11_9943
//! doc: spec
//! section: 29.11
//! title: a terminal accessor over a string-element iterator stays silent
//! rule: Any receiver whose **element type is value, `string`, or runtime-managed**
//!     | Forced | No borrow is produced
//! cites: 29.11, 28.9
//! expect: quiet
//! notes: Harvested from the F2 #3302 review (r43-c85-f2-3302 quiet_string_element). The adopting-looking `yield return s` of a frame-owned local yields a `string`, a runtime-managed type: no borrow is produced, so the warning does not apply (the table's last row).
module Conf;

public class Program
  public static method Names(n: int): IEnumerable<string>
    var i := 0;
    while i < n do
      var s := $"n{i}";
      yield return s;
      i++;
    end;
  end Names;

  public static method Use()
    var r := Names(3).First();
    Console.WriteLine(r);
  end Use;
end Program;
