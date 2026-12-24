// §31.2.3, v0.377 (#10987): "A class or an interface that reaches the earlier arm's
// interface by extension or by variance (§12.9) is covered in the same way." The
// later arm can never be entered and draws the warning.
//
// The arms that must not warn (a value argument, a nullable argument, the
// opposite direction) are conformance corpus cases: they are silent on the base
// as well.

#include "support/sema_support.hpp"
#include "test_harness.hpp"

using bezel::test::parseAndTypecheckGated;

namespace {

// The message of the only unreachable-arm warning that the arms draw, or "".
std::string unreachableWarning(const std::string& arms) {
    auto r = parseAndTypecheckGated(R"BZ(
module M;
public class Animal
end Animal;
public class Dog: Animal
end Dog;
public interface IDetail<out T>
  method Detail(): T?;
end IDetail;
public interface ISink<in T>
  method Put(x: T);
end ISink;
public class DogError: Exception, IDetail<Dog>, ISink<ISink<Dog>>
  public constructor(m: string)
    base(m);
  end constructor;
  public method Detail(): Dog? => null;
  public method Put(x: ISink<Dog>)
  end Put;
end DogError;
public class Program
  public static method Main()
    try
      throw new DogError("x");
    catch
)BZ" + arms + R"BZ(
    end;
  end Main;
end Program;
)BZ");
    std::string found;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Warning)
            return "not a warning: " + d.message;
        if (d.message.find("31.2.3") == std::string::npos) continue;
        if (!found.empty()) return "two warnings";
        found = d.message;
    }
    return found;
}

bool names(const std::string& message, const std::string& needle) {
    return message.find("unreachable") != std::string::npos &&
           message.find(needle) != std::string::npos;
}

}  // namespace

BEZEL_TEST(catch_arm_covered_by_variance_10987, interface_arm_spec_31_2_3) {
    BEZEL_EXPECT_TRUE(names(unreachableWarning(
                                "IDetail<Animal> => Console.WriteLine(\"a\"),"
                                "IDetail<Dog> => Console.WriteLine(\"b\")"),
                            "IDetail<Animal>"));
    BEZEL_EXPECT_TRUE(names(unreachableWarning(
                                "ISink<Dog> => Console.WriteLine(\"a\"),"
                                "ISink<Object> => Console.WriteLine(\"b\")"),
                            "ISink<Dog>"));
}

// The class lists `ISink<ISink<Dog>>`, which converts to `ISink<ISink<Animal>>`:
// the direction turns twice.
BEZEL_TEST(catch_arm_covered_by_variance_10987, class_arm_spec_31_2_3) {
    BEZEL_EXPECT_TRUE(names(unreachableWarning(
                                "IDetail<Object> => Console.WriteLine(\"a\"),"
                                "DogError => Console.WriteLine(\"b\")"),
                            "IDetail<Object>"));
    BEZEL_EXPECT_TRUE(names(unreachableWarning(
                                "ISink<ISink<Animal>> => Console.WriteLine(\"a\"),"
                                "DogError => Console.WriteLine(\"b\")"),
                            "ISink<ISink<Animal>>"));
}
