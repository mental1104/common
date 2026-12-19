import doctest
from pathlib import Path


def test_token_bucket_readme():
    # 直接执行发布给使用者的示例，覆盖获取、装饰器返回值和取消结果。
    readme = Path(__file__).resolve().parents[2] / "README.md"
    section = readme.read_text(encoding="utf-8").split("### TokenBucket 阻塞限流\n", 1)[1]
    example = section.split("```pycon\n", 1)[1].split("```", 1)[0]
    test = doctest.DocTestParser().get_doctest(example, {}, "TokenBucket", str(readme), 0)
    result = doctest.DocTestRunner().run(test)
    assert result.attempted > 0
    assert result.failed == 0
