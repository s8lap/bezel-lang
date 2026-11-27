module LibB;
import LibA;

public class B
  public static method Fwd(a: Tag): Tag => A.Id(a);

  public static method ReadVia(a: Tag): int => A.Len(a);

  public static method FwdTwice(a: Tag, b: Tag): Tag
    var n := A.Len(a);
    return A.Id(b);
  end FwdTwice;
end B;
