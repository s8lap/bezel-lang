//! case: s22_4_9733
//! doc: spec
//! section: 22.4
//! title: two sibling ifs with distinct TryPop recipients leave both readable after the ifs
//! rule: The variable's scope is the enclosing block, from the call onward. It is in scope in both
//!   branches of any surrounding `if` and after the call.
//! cites: 22.4
//! expect: run
//! output: a
//!   b
//!   end 21
//! notes: Harvested from the #9798 review (r43-rev-c230ff-9750, probe
//!   N09_sibling_distinct_names_trace; the destructor lines are dropped, which would need the
//!   reverse-declaration auto-drop order). Each recipient's scope is the enclosing block from
//!   its call onward.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main(): int
    using var st := new OwningStack<Pt>();
    st.Push(new Pt(1));
    st.Push(new Pt(2));
    if st.TryPop(out var a) then Console.WriteLine("a"); end;
    if st.TryPop(out var b) then Console.WriteLine("b"); end;
    Console.WriteLine("end " + a!.v.ToString() + b!.v.ToString());
    return 0;
  end Main;
end Program;
