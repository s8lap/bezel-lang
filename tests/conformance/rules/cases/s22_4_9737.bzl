//! case: s22_4_9737
//! doc: spec
//! section: 22.4
//! title: an out using var recipient stays in scope across an await and is disposed at the async body's end
//! rule: conn is owned and non-null here; disposed at end of enclosing block
//! cites: 22.4, 28.10, 30.1
//! expect: run
//! output: then
//!   after-await 7
//!   dtor 7
//! notes: Harvested from the #9798 review (r43-rev-c230ff-9750, probe
//!   N22bc_async_trace_noreturn_using).
module Conf;

public class Tr
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
  destructor Console.WriteLine("dtor " + this.v.ToString()); end destructor;
end Tr;

public class Program
  public static async method Main(): Task<int>
    using var st := new OwningStack<Tr>();
    st.Push(new Tr(7));
    if st.TryPop(out using var b) then Console.WriteLine("then"); end;
    await Task.Delay(1);
    Console.WriteLine("after-await " + b!.v.ToString());
    return 0;
  end Main;
end Program;
