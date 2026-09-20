#include "MultiSceneView.h"

void MultiSceneView::addBackend (std::unique_ptr<SceneView> theBackend)
{
  const size_t anIndex = myBackends.size();
  myBackends.push_back (std::move (theBackend));
  if (myActive == nullptr)
    myActive = myBackends.front().get();
  myBackends[anIndex]->setSelectionChangedCallback ([this, anIndex] { onBackendSelectionChanged (anIndex); });
}

void MultiSceneView::setSelectionChangedCallback (std::function<void()> theCallback)
{
  myUiCallback = std::move (theCallback);
}

void MultiSceneView::fitAll()
{
  for (auto& aBackend : myBackends)
    aBackend->fitAll();
}

void MultiSceneView::selectRoots (const std::vector<std::string>& theRootEntries)
{
  for (auto& aBackend : myBackends)
    aBackend->selectRoots (theRootEntries);
}

std::vector<std::string> MultiSceneView::selectedRootEntries() const
{
  return activeBackend()->selectedRootEntries();
}

void MultiSceneView::setDisplayShaded (bool theShaded)
{
  for (auto& aBackend : myBackends)
    aBackend->setDisplayShaded (theShaded);
}

void MultiSceneView::setSelectionMode (SelectionMode theMode)
{
  for (auto& aBackend : myBackends)
    aBackend->setSelectionMode (theMode);
}

SelectionMode MultiSceneView::selectionMode() const
{
  return activeBackend()->selectionMode();
}

PickSummary MultiSceneView::pickSummary() const
{
  return activeBackend()->pickSummary();
}

void MultiSceneView::setVisibilityOfSelected (bool theToShow)
{
  // 各后端各自的“当前选中”通常已由选择传播保持一致；遍历执行即可
  for (auto& aBackend : myBackends)
    aBackend->setVisibilityOfSelected (theToShow);
}

void MultiSceneView::onBackendSelectionChanged (size_t theBackendIndex)
{
  if (mySyncing)
    return; // 跨后端同步引起的变化，不再次传播

  myActive = myBackends[theBackendIndex].get();
  const std::vector<std::string> aRoots = myActive->selectedRootEntries();

  mySyncing = true;
  for (size_t anIter = 0; anIter < myBackends.size(); ++anIter)
  {
    if (anIter != theBackendIndex)
      myBackends[anIter]->selectRoots (aRoots); // 其他后端静默同步高亮
  }
  mySyncing = false;

  if (myUiCallback)
    myUiCallback();
}

SceneView* MultiSceneView::activeBackend() const
{
  return myActive != nullptr ? myActive : (myBackends.empty() ? nullptr : myBackends.front().get());
}
