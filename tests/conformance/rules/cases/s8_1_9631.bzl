//! case: s8_1_9631
//! doc: spec
//! section: 8.1
//! title: a user class keeps its own ToString through interface-typed and Object-typed variables
//! rule: public virtual method ToString(): string;
//! cites: 8.1, 8.5
//! expect: run
//! stdout: 600
//! issue: 9775
//! notes: Harvested from the #9775 review (r43-rev-c215-9775, probe o1b_user: the over-reach control, green
//!   on both arms; this half is the user-class legs). ToString is virtual (8.1), so V's override answers
//!   through the IT-typed and Object-typed variables ("V!"), and U, which declares none, takes the 8.5
//!   class default, a non-empty qualified name. Trace per pass: three conditions hold, 200 passes print 600.
module Conf;

public class U
end U;

public interface IT
  method Name(): string;
end IT;

public class V: IT
  public method Name(): string
    return "v";
  end Name;
  public override method ToString(): string
    return "V!";
  end ToString;
end V;

public class Program
  public static method Main()
    var i := 0;
    var ok := 0;
    while i < 200 do
      var u := new U();
      var s := u.ToString();
      if s.Length > 0 then
        ok := ok + 1;
      end if;
      var v: IT := new V();
      var s2 := v.ToString();
      if s2 = "V!" then
        ok := ok + 1;
      end if;
      var o: Object := new V();
      if o.ToString() = "V!" then
        ok := ok + 1;
      end if;
      i := i + 1;
    end while;
    Console.WriteLine(ok);
  end Main;
end Program;
