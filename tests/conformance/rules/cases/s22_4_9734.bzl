//! case: s22_4_9734
//! doc: spec
//! section: 22.4
//! title: an out using var recipient is disposed at the enclosing block's end, after the code following the if
//! rule: conn is owned and non-null here; disposed at end of enclosing block
//! cites: 22.4, 28.10
//! expect: run
//! output: then
//!   after-if
//!   7
//!   dtor 7
//! notes: Harvested from the #9798 review (r43-rev-c230ff-9750, probe N10_using_var_trace). The
//!   recipient is not disposed at the end of the if.
module Conf;

public class Tr
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
  destructor Console.WriteLine("dtor " + this.v.ToString()); end destructor;
end Tr;

public class Program
  public static method Main(): int
    using var st := new OwningStack<Tr>();
    st.Push(new Tr(7));
    if st.TryPop(out using var b) then Console.WriteLine("then"); end;
    Console.WriteLine("after-if");
    Console.WriteLine(b!.v);
    return 0;
  end Main;
end Program;
