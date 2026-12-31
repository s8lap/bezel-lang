// Issue #6123 — a `Task<Object>` did not dispose a class instance that it owned, and an
// `Object` local that held one was destroyed by the frame that returned it.
//
// §30.5 (v0.387), Pattern A, kind 1: "a fresh owned value (a `return` of an owned
// expression — a fresh producer, or a named owned binding of the body ...): the task
// **owns the result** and its destructor disposes it directly".
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::wrongRuns;

namespace {

// `body` is the body of `Get`; `Main` awaits it 50 times and prints the first result.
std::string program(const std::string& body) {
    return R"(module M;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Dq
  public id: int;
  public constructor(i: int) this.id := i; end constructor;
  destructor if this.id < 100 then Console.WriteLine("D" + this.id.ToString()); end; end destructor;
end Dq;
public class Program
  static async method Get(n: int): Task<Object>
    )" + body + R"(
  end Get;
  static async method Go(n: int): Task
    using var t := Get(n);
    var r := await t;
    var d := r as Dq;
    if n = 0 then
      if d is not null then Console.WriteLine(d.id); else Console.WriteLine(r); end;
    end;
  end Go;
  public static async method Main(): Task<int>
    var i := 0;
    while i < 50 do await Go(i * 100); i := i + 1; end;
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(task_object_class_instance_6123, the_task_disposes_what_it_owns_spec_30_5) {
    BEZEL_EXPECT_EQ(
        wrongRuns({
            {"a fresh producer", program("return new Dq(n + 3);"), "3\nD3\n"},
            {"a local beside another return",
             program("var o: Object := new Dq(n + 1); if n < 0 then return new Dq(n + 2); end; "
                     "return o;"),
             "1\nD1\n"},
            {"a conditional",
             program("return (if n = 0 then new Dq(n + 4) else new Dq(n + 5));"), "4\nD4\n"},
            {"a moved local",
             program("var o: Object := new Dq(n + 6); var p: Object := move o; return p;"),
             "6\nD6\n"},
            {"a cast producer", program("return new Dq(n + 7) as Object;"), "7\nD7\n"},
            {"across an await",
             program("var o: Object := new Dq(n + 8); await Task.Delay(0); return o;"),
             "8\nD8\n"},
        }),
        "");
}

// The disposer of an owning collection disposes its elements too (§41.1).
BEZEL_TEST(task_object_class_instance_6123, the_task_disposes_an_owning_collection_spec_30_5) {
    BEZEL_EXPECT_EQ(
        wrongRuns({
            {"dictionary",
             program("var d := new OwningDictionary<int, Dq>(); d.Add(1, new Dq(n + 3)); "
                     "d.Add(2, new Dq(n + 3)); return d;"),
             "System.Collections.Generic.OwningDictionary<int, M.Dq>\nD3\nD3\n"},
            {"linked list",
             program("var d := new OwningLinkedList<Dq>(); d.AddLast(new Dq(n + 4)); "
                     "await Task.Delay(0); return d;"),
             "System.Collections.Generic.OwningLinkedList<M.Dq>\nD4\n"},
        }),
        "");
}

// §8.6: "a value type is used where `Object` ... is expected". The result was the raw
// value, and the reader took it for an address.
BEZEL_TEST(task_object_class_instance_6123, a_value_result_is_boxed_spec_8_6) {
    BEZEL_EXPECT_EQ(wrongRuns({{"a literal", program("return 7;"), "7\n"}}), "");
}

// Each return says what the task owes its own value, also when a `finally` runs between
// the return and the end of the body. A borrow stays with its owner.
BEZEL_TEST(task_object_class_instance_6123, each_return_through_a_finally_is_judged_spec_30_5) {
    const std::string source = R"(module M;
import System;
import System.Threading.Tasks;
public class Dq
  public id: int;
  public constructor(i: int) this.id := i; end constructor;
  destructor Console.WriteLine("D" + this.id.ToString()); end destructor;
end Dq;
public class Program
  static async method Get(n: int, p: Object): Task<Object>
    try
      if n = 0 then return p; end;
      if n = 1 then return n; end;
      return new Dq(n + 10);
    finally Console.WriteLine("f"); end;
  end Get;
  static async method Raise(n: int, p: Object): Task<Object>
    try
      var o: Object := new Dq(n + 20); try return o; finally if n = 0 then throw new Exception("x"); end; end;
    catch Exception => Console.WriteLine("c") end;
    return p;
  end Raise;
  public static async method Main(): Task<int>
    var i := 0;
    while i < 3 do
      using var q := new Dq(i);
      do using var t := Get(i, q); var r := await t; Console.WriteLine(r is Dq); end;
      do using var t := Raise(i, q); var r := await t; Console.WriteLine(r is Dq); end;
      Console.WriteLine(q.id);
      i := i + 1;
    end;
    return 0;
  end Main;
end Program;
)";
    BEZEL_EXPECT_EQ(wrongRuns({{"mixed", source,
                                "f\nTrue\nD20\nc\nTrue\n0\nD0\n"
                                "f\nFalse\nTrue\nD21\n1\nD1\n"
                                "f\nTrue\nD12\nTrue\nD22\n2\nD2\n"}}),
                    "");
}
