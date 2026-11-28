//! case: s8_5_9634
//! doc: spec
//! section: 8.5
//! title: a builder, an array and a positional record keep their own ToString renderings
//! rule: For classes: the type's **qualified name**
//! cites: 8.1, 8.5
//! expect: run
//! stdout: 600
//! issue: 9775
//! notes: Harvested from the #9775 review (r43-rev-c215-9775, probe o1b_user: the over-reach control, green
//!   on both arms; this half is the builtin legs). Array<int> is a class without a ToString of its own, so
//!   it takes the 8.5 class default (non-empty); the positional record R takes the 8.5 record default
//!   (non-empty); StringBuilder renders the text it holds (stdlib). Trace per pass: three conditions hold,
//!   200 passes print 600.
module Conf;

public record R(A: int, B: string);

public class Program
  public static method Main()
    var i := 0;
    var ok := 0;
    while i < 200 do
      var sb := new StringBuilder();
      sb.Append("x");
      var s3 := sb.ToString();
      if s3 = "x" then
        ok := ok + 1;
      end if;
      var l := new Array<int>();
      var s4 := l.ToString();
      if s4.Length > 0 then
        ok := ok + 1;
      end if;
      var r := new R(1, "a");
      var s5 := r.ToString();
      if s5.Length > 0 then
        ok := ok + 1;
      end if;
      i := i + 1;
    end while;
    Console.WriteLine(ok);
  end Main;
end Program;
