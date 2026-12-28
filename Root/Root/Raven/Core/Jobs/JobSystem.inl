namespace Raven
{

template<typename Function>
auto JobSystem::Submit(Function&& function) -> std::future<std::invoke_result_t<Function>>
{
    using Result = std::invoke_result_t<Function>;
    auto task = std::make_shared<std::packaged_task<Result()>>(std::forward<Function>(function));
    auto future = task->get_future();
    if (Enqueue([task]() { (*task)(); }) == false)
    {
        return {};
    }
    return future;
}

} // namespace Raven
